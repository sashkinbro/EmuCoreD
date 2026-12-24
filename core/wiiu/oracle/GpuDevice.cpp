// SPDX-License-Identifier: GPL-3.0-or-later
#include "GpuDevice.h"

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
#include <glslang/Public/ShaderLang.h>
#include <glslang/SPIRV/GlslangToSpv.h>
#include <dlfcn.h>

namespace oracle
{
	namespace
	{
		constexpr VkFormat kFormat = VK_FORMAT_R32G32B32A32_SINT;
		constexpr uint32 kUniformBytes = 60 * 1024;
		constexpr uint32 kReadbackBytes = kLanes * kTargets * 16;

		TBuiltInResource Limits()
		{
			TBuiltInResource r;
			memset(&r, 0, sizeof(r));
			for (int* value = &r.maxLights; value < reinterpret_cast<int*>(&r.limits); value++)
				*value = 64;
			r.maxVertexUniformComponents = r.maxFragmentUniformComponents = r.maxVertexUniformVectors = r.maxFragmentUniformVectors = 65536;
			r.minProgramTexelOffset = -8, r.maxProgramTexelOffset = 7;
			r.maxDrawBuffers = kTargets;
			auto& l = r.limits;
			l.nonInductiveForLoops = l.whileLoops = l.doWhileLoops = l.generalUniformIndexing = l.generalAttributeMatrixVectorIndexing =
				l.generalVaryingIndexing = l.generalSamplerIndexing = l.generalVariableIndexing = l.generalConstantMatrixVectorIndexing = true;
			return r;
		}

		bool Compile(EShLanguage stage, const std::string& glsl, std::vector<uint32>& spirv, std::string& error)
		{
			static const TBuiltInResource limits = Limits();
			glslang::TShader shader(stage);
			const char* text = glsl.c_str();
			shader.setStrings(&text, 1);
			shader.setEnvInput(glslang::EShSourceGlsl, stage, glslang::EShClientVulkan, 100);
			shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_1);
			shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_3);
			const EShMessages rules = (EShMessages)(EShMsgSpvRules | EShMsgVulkanRules);
			glslang::TProgram program;
			if (!shader.parse(&limits, 450, false, rules))
			{
				error = shader.getInfoLog();
				return false;
			}
			program.addShader(&shader);
			if (!program.link(rules) || !program.mapIO())
			{
				error = program.getInfoLog();
				return false;
			}
			glslang::SpvOptions options; // as the core has them
			options.disableOptimizer = getenv("ORACLE_NOOPT") != nullptr;
			options.optimizeSize = true;
			spv::SpvBuildLogger logger;
			glslang::GlslangToSpv(*program.getIntermediate(stage), spirv, &logger, &options);
			return true;
		}

#define ORACLE_VK(X) X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceFeatures) X(vkGetPhysicalDeviceMemoryProperties) \
	X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkCreateDevice) X(vkGetDeviceQueue) X(vkCreateImage) X(vkCreateImageView) \
	X(vkCreateBuffer) X(vkGetImageMemoryRequirements) X(vkGetBufferMemoryRequirements) X(vkAllocateMemory) X(vkMapMemory) \
	X(vkBindImageMemory) X(vkBindBufferMemory) X(vkCreateRenderPass) X(vkCreateFramebuffer) X(vkCreateShaderModule) \
	X(vkDestroyShaderModule) X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) X(vkCreatePipelineLayout) \
	X(vkDestroyPipelineLayout) X(vkCreateDescriptorPool) X(vkResetDescriptorPool) X(vkAllocateDescriptorSets) \
	X(vkUpdateDescriptorSets) X(vkCreateGraphicsPipelines) X(vkDestroyPipeline) X(vkCreateCommandPool) \
	X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkCmdBeginRenderPass) X(vkCmdEndRenderPass) \
	X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdDraw) X(vkCmdCopyImageToBuffer) X(vkCmdPipelineBarrier) \
	X(vkQueueSubmit) X(vkQueueWaitIdle)

		class Device final : public GpuDevice
		{
		public:
			bool Init(std::string& error)
			{
				glslang::InitializeProcess();
				void* library = dlopen("libvulkan.so", RTLD_NOW);
				auto load = library ? (PFN_vkGetInstanceProcAddr)dlsym(library, "vkGetInstanceProcAddr") : nullptr;
				if (!load)
					return error = "no libvulkan.so", false;
				VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
				app.apiVersion = VK_API_VERSION_1_1;
				VkInstanceCreateInfo instanceInfo{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
				instanceInfo.pApplicationInfo = &app;
				VkInstance instance;
				if (((PFN_vkCreateInstance)load(nullptr, "vkCreateInstance"))(&instanceInfo, nullptr, &instance) != VK_SUCCESS)
					return error = "no Vulkan instance", false;
#define X(name) if (!(name = (PFN_##name)load(instance, #name))) return error = "no " #name, false;
				ORACLE_VK(X)
#undef X
				uint32 count = 1;
				VkPhysicalDevice physical;
				((PFN_vkEnumeratePhysicalDevices)load(instance, "vkEnumeratePhysicalDevices"))(instance, &count, &physical);
				if (count == 0)
					return error = "no GPU", false;
				VkPhysicalDeviceProperties properties;
				vkGetPhysicalDeviceProperties(physical, &properties);
				vkGetPhysicalDeviceMemoryProperties(physical, &m_memory);
				m_name = properties.deviceName;
				if (properties.limits.maxColorAttachments < kTargets || properties.limits.maxUniformBufferRange < kUniformBytes)
					return error = "the GPU's limits are too low", false;
				std::array<VkQueueFamilyProperties, 16> families;
				count = families.size();
				vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families.data());
				uint32 family = 0;
				while (family < count && !(families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT))
					family++;
				const float priority = 1.0f;
				VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
				queueInfo.queueFamilyIndex = family, queueInfo.queueCount = 1, queueInfo.pQueuePriorities = &priority;
				VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
				deviceInfo.queueCreateInfoCount = 1, deviceInfo.pQueueCreateInfos = &queueInfo;
				const char* floatControls = "VK_KHR_shader_float_controls";
				deviceInfo.enabledExtensionCount = 1, deviceInfo.ppEnabledExtensionNames = &floatControls;
				if (vkCreateDevice(physical, &deviceInfo, nullptr, &m_device) != VK_SUCCESS)
					return error = "no Vulkan device", false;
				vkGetDeviceQueue(m_device, family, 0, &m_queue);

				MakeTargets();
				m_uniforms = MakeBuffer(kUniformBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, m_uniformData);
				m_readback = MakeBuffer(kReadbackBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, m_readbackData);

				const VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1};
				VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
				poolInfo.maxSets = 2, poolInfo.poolSizeCount = 1, poolInfo.pPoolSizes = &poolSize;
				vkCreateDescriptorPool(m_device, &poolInfo, nullptr, &m_descriptors);
				VkCommandPoolCreateInfo commandPoolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
				commandPoolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, commandPoolInfo.queueFamilyIndex = family;
				VkCommandPool commandPool;
				vkCreateCommandPool(m_device, &commandPoolInfo, nullptr, &commandPool);
				VkCommandBufferAllocateInfo commandInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
				commandInfo.commandPool = commandPool, commandInfo.commandBufferCount = 1;
				vkAllocateCommandBuffers(m_device, &commandInfo, &m_commands);

				std::vector<uint32> spirv;
				if (!Compile(EShLangVertex, "#version 450\nvoid main(){ gl_Position = vec4(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0, 0.0, 1.0); }", spirv, error))
					return false;
				m_vertexShader = Module(spirv);
				return true;
			}

			const std::string& Name() const override { return m_name; }

			bool Run(const std::string& glsl, uint32 binding, const std::vector<uint32>& uniforms,
				std::array<LaneOutput, kLanes>& out, std::string& error) override
			{
				std::vector<uint32> spirv;
				if (!Compile(EShLangFragment, glsl, spirv, error))
					return false;
				if (uniforms.size() * 4 > kUniformBytes)
					return error = "too many uniforms", false;
				memcpy(m_uniformData, uniforms.data(), uniforms.size() * 4);

				const VkDescriptorSetLayoutBinding slot{binding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
				VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
				VkDescriptorSetLayout sets[2];
				vkCreateDescriptorSetLayout(m_device, &setInfo, nullptr, &sets[0]);
				setInfo.bindingCount = 1, setInfo.pBindings = &slot;
				vkCreateDescriptorSetLayout(m_device, &setInfo, nullptr, &sets[1]);
				VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
				layoutInfo.setLayoutCount = 2, layoutInfo.pSetLayouts = sets;
				VkPipelineLayout layout;
				vkCreatePipelineLayout(m_device, &layoutInfo, nullptr, &layout);
				vkResetDescriptorPool(m_device, m_descriptors, 0);
				VkDescriptorSetAllocateInfo allocateInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
				allocateInfo.descriptorPool = m_descriptors, allocateInfo.descriptorSetCount = 2, allocateInfo.pSetLayouts = sets;
				VkDescriptorSet bound[2];
				vkAllocateDescriptorSets(m_device, &allocateInfo, bound);
				const VkDescriptorBufferInfo bufferInfo{m_uniforms, 0, kUniformBytes};
				VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
				write.dstSet = bound[1], write.dstBinding = binding, write.descriptorCount = 1;
				write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, write.pBufferInfo = &bufferInfo;
				vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);

				const VkShaderModule pixelShader = Module(spirv);
				const VkPipeline pipeline = Pipeline(pixelShader, layout);
				const bool ok = pipeline != VK_NULL_HANDLE && Draw(pipeline, layout, bound);
				if (ok)
				{
					const uint32* pixels = static_cast<const uint32*>(m_readbackData);
					for (uint32 target = 0; target < kTargets; target++)
						for (uint32 lane = 0; lane < kLanes; lane++)
							memcpy(&out[lane][target * 4], pixels + (target * kLanes + lane) * 4, 16);
					vkDestroyPipeline(m_device, pipeline, nullptr);
				}
				else
					error = "the driver refused the shader";
				vkDestroyShaderModule(m_device, pixelShader, nullptr);
				vkDestroyPipelineLayout(m_device, layout, nullptr);
				for (VkDescriptorSetLayout set : sets)
					vkDestroyDescriptorSetLayout(m_device, set, nullptr);
				return ok;
			}

		private:
#define X(name) PFN_##name name{};
			ORACLE_VK(X)
#undef X

			VkShaderModule Module(const std::vector<uint32>& spirv)
			{
				VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
				info.codeSize = spirv.size() * 4, info.pCode = spirv.data();
				VkShaderModule module = VK_NULL_HANDLE;
				vkCreateShaderModule(m_device, &info, nullptr, &module);
				return module;
			}

			uint32 MemoryType(uint32 allowed, VkMemoryPropertyFlags wanted) const
			{
				for (uint32 i = 0; i < m_memory.memoryTypeCount; i++)
					if ((allowed >> i & 1) && (m_memory.memoryTypes[i].propertyFlags & wanted) == wanted)
						return i;
				return 0;
			}

			VkDeviceMemory Allocate(const VkMemoryRequirements& needs, VkMemoryPropertyFlags wanted)
			{
				VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
				info.allocationSize = needs.size, info.memoryTypeIndex = MemoryType(needs.memoryTypeBits, wanted);
				VkDeviceMemory memory = VK_NULL_HANDLE;
				vkAllocateMemory(m_device, &info, nullptr, &memory);
				return memory;
			}

			VkBuffer MakeBuffer(uint32 size, VkBufferUsageFlags usage, void*& mapped)
			{
				VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
				info.size = size, info.usage = usage;
				VkBuffer buffer;
				vkCreateBuffer(m_device, &info, nullptr, &buffer);
				VkMemoryRequirements needs;
				vkGetBufferMemoryRequirements(m_device, buffer, &needs);
				const VkDeviceMemory memory = Allocate(needs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
				vkBindBufferMemory(m_device, buffer, memory, 0);
				vkMapMemory(m_device, memory, 0, VK_WHOLE_SIZE, 0, &mapped);
				return buffer;
			}

			void MakeTargets()
			{
				std::array<VkAttachmentDescription, kTargets> attachments{};
				std::array<VkAttachmentReference, kTargets> references{};
				std::array<VkImageView, kTargets> views{};
				for (uint32 i = 0; i < kTargets; i++)
				{
					VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
					info.imageType = VK_IMAGE_TYPE_2D, info.format = kFormat, info.extent = {kLanes, 1, 1};
					info.mipLevels = info.arrayLayers = 1, info.samples = VK_SAMPLE_COUNT_1_BIT;
					info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
					vkCreateImage(m_device, &info, nullptr, &m_images[i]);
					VkMemoryRequirements needs;
					vkGetImageMemoryRequirements(m_device, m_images[i], &needs);
					vkBindImageMemory(m_device, m_images[i], Allocate(needs, 0), 0);
					VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
					view.image = m_images[i], view.viewType = VK_IMAGE_VIEW_TYPE_2D, view.format = kFormat;
					view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
					vkCreateImageView(m_device, &view, nullptr, &views[i]);
					attachments[i].format = kFormat, attachments[i].samples = VK_SAMPLE_COUNT_1_BIT;
					attachments[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, attachments[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
					attachments[i].finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
					references[i] = {i, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
				}
				VkSubpassDescription subpass{};
				subpass.colorAttachmentCount = kTargets, subpass.pColorAttachments = references.data();
				const VkSubpassDependency after{0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
					VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0};
				VkRenderPassCreateInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
				pass.attachmentCount = kTargets, pass.pAttachments = attachments.data();
				pass.subpassCount = 1, pass.pSubpasses = &subpass, pass.dependencyCount = 1, pass.pDependencies = &after;
				vkCreateRenderPass(m_device, &pass, nullptr, &m_pass);
				VkFramebufferCreateInfo frame{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
				frame.renderPass = m_pass, frame.attachmentCount = kTargets, frame.pAttachments = views.data();
				frame.width = kLanes, frame.height = frame.layers = 1;
				vkCreateFramebuffer(m_device, &frame, nullptr, &m_frame);
			}

			VkPipeline Pipeline(VkShaderModule pixelShader, VkPipelineLayout layout)
			{
				if (pixelShader == VK_NULL_HANDLE)
					return VK_NULL_HANDLE;
				VkPipelineShaderStageCreateInfo stages[2]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}, {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
				stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT, stages[0].module = m_vertexShader, stages[0].pName = "main";
				stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT, stages[1].module = pixelShader, stages[1].pName = "main";
				const VkPipelineVertexInputStateCreateInfo input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
				VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
				assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
				const VkViewport viewport{0, 0, kLanes, 1, 0, 1};
				const VkRect2D scissor{{0, 0}, {kLanes, 1}};
				VkPipelineViewportStateCreateInfo view{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
				view.viewportCount = view.scissorCount = 1, view.pViewports = &viewport, view.pScissors = &scissor;
				VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
				raster.lineWidth = 1.0f;
				VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
				samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
				std::array<VkPipelineColorBlendAttachmentState, kTargets> blends{};
				for (auto& blend : blends)
					blend.colorWriteMask = 0xF;
				VkPipelineColorBlendStateCreateInfo blending{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
				blending.attachmentCount = kTargets, blending.pAttachments = blends.data();
				VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
				info.stageCount = 2, info.pStages = stages, info.pVertexInputState = &input, info.pInputAssemblyState = &assembly;
				info.pViewportState = &view, info.pRasterizationState = &raster, info.pMultisampleState = &samples;
				info.pColorBlendState = &blending, info.layout = layout, info.renderPass = m_pass;
				VkPipeline pipeline = VK_NULL_HANDLE;
				if (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline) != VK_SUCCESS)
					return VK_NULL_HANDLE;
				return pipeline;
			}

			bool Draw(VkPipeline pipeline, VkPipelineLayout layout, const VkDescriptorSet (&sets)[2])
			{
				VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
				begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
				vkBeginCommandBuffer(m_commands, &begin);
				std::array<VkClearValue, kTargets> clears{};
				VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
				pass.renderPass = m_pass, pass.framebuffer = m_frame, pass.renderArea = {{0, 0}, {kLanes, 1}};
				pass.clearValueCount = kTargets, pass.pClearValues = clears.data();
				vkCmdBeginRenderPass(m_commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
				vkCmdBindPipeline(m_commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
				vkCmdBindDescriptorSets(m_commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 2, sets, 0, nullptr);
				vkCmdDraw(m_commands, 3, 1, 0, 0);
				vkCmdEndRenderPass(m_commands);
				for (uint32 i = 0; i < kTargets; i++)
				{
					VkBufferImageCopy copy{};
					copy.bufferOffset = i * kLanes * 16;
					copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, copy.imageExtent = {kLanes, 1, 1};
					vkCmdCopyImageToBuffer(m_commands, m_images[i], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m_readback, 1, &copy);
				}
				VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
				barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
				vkCmdPipelineBarrier(m_commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
				vkEndCommandBuffer(m_commands);
				VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
				submit.commandBufferCount = 1, submit.pCommandBuffers = &m_commands;
				return vkQueueSubmit(m_queue, 1, &submit, VK_NULL_HANDLE) == VK_SUCCESS && vkQueueWaitIdle(m_queue) == VK_SUCCESS;
			}

			std::string m_name;
			VkPhysicalDeviceMemoryProperties m_memory{};
			VkDevice m_device{};
			VkQueue m_queue{};
			std::array<VkImage, kTargets> m_images{};
			VkRenderPass m_pass{};
			VkFramebuffer m_frame{};
			VkBuffer m_uniforms{}, m_readback{};
			void* m_uniformData{};
			void* m_readbackData{};
			VkDescriptorPool m_descriptors{};
			VkCommandBuffer m_commands{};
			VkShaderModule m_vertexShader{};
		};
	} // namespace

	std::unique_ptr<GpuDevice> GpuDevice::Open(std::string& error)
	{
		auto device = std::make_unique<Device>();
		if (!device->Init(error))
			return nullptr;
		return device;
	}
} // namespace oracle
