// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import com.sbro.emucored.R

private val OFF_ON = R.string.help_preview_off to R.string.help_preview_on

/** On the game scene the user picked; the same picture changes in place. */
private fun splitScene(drawer: PreviewDrawer, labels: Pair<Int, Int>? = OFF_ON, text: PreviewLabelText? = null) =
    CustomPreview(drawer, usesScene = true, labels = labels, labelText = text)

/** On the game scene, two whole pictures next to each other. */
private fun sideScene(drawer: PreviewDrawer, labels: Pair<Int, Int>? = OFF_ON, text: PreviewLabelText? = null) =
    CustomPreview(drawer, usesScene = true, layout = PreviewLayout.SideBySide, labels = labels, labelText = text)

/** A drawing of its own (the GameCube-style world, a close-up), changing in place. */
private fun split(drawer: PreviewDrawer, labels: Pair<Int, Int>? = OFF_ON, text: PreviewLabelText? = null) =
    CustomPreview(drawer, usesScene = false, labels = labels, labelText = text)

/** A drawing of its own or a diagram, two whole pictures next to each other. */
private fun side(drawer: PreviewDrawer, labels: Pair<Int, Int>? = OFF_ON, text: PreviewLabelText? = null) =
    CustomPreview(drawer, usesScene = false, layout = PreviewLayout.SideBySide, labels = labels, labelText = text)

/**
 * Help previews for the ECD (GameCube / Wii) graphics options. The drawers live in the
 * GcWiiGfxPreviews*.kt files next to this one (Kit, Scene, Surfaces, Pipeline, Shaders).
 */
internal val gcWiiPreviews: List<Pair<Int, CustomPreview>> = listOf(
    // Backend and picture size.
    R.string.core_option_help_graphics_backend to
        side(dgGraphicsBackend, R.string.settings_renderer_vulkan to R.string.settings_renderer_opengl),
    R.string.core_option_help_resolution to splitScene(dgResolution, null, previewTexts("1×", "3×")),
    R.string.core_option_help_aspect_ratio_gcwii to
        sideScene(dgAspectRatio, R.string.settings_aspect_ratio_43 to R.string.settings_aspect_ratio_169),
    R.string.core_option_help_widescreen_hack to side(dgWidescreenHack),
    R.string.core_option_help_vsync to splitScene(dgVsync),

    // Filtering and anti-aliasing.
    R.string.core_option_help_msaa to splitScene(dgMsaa, null, PreviewLabelText {
        it.getString(R.string.settings_core_choice_disabled) to "4× MSAA"
    }),
    R.string.core_option_help_anisotropy to splitScene(dgAnisotropy, null, previewTexts("1×", "16×")),
    R.string.core_option_help_texture_filtering to
        split(dgTextureFiltering, R.string.core_option_nearest to R.string.core_option_linear),

    // Shaders.
    R.string.core_option_help_shader_compilation to
        sideScene(dgShaderCompilation, R.string.gcwii_choice_specialized to R.string.gcwii_choice_hybrid),
    R.string.core_option_help_shader_cache to side(dgShaderCache),
    R.string.core_option_help_wait_for_shaders to sideScene(dgWaitForShaders),
    R.string.core_option_help_backend_multithreading to side(dgBackendMultithreading),

    // EFB and XFB.
    R.string.core_option_help_skip_efb_access to side(dgSkipEfbAccess),
    R.string.core_option_help_efb_texture_only to side(dgEfbTextureOnly),
    R.string.core_option_help_xfb_texture_only to side(dgXfbTextureOnly),
    R.string.core_option_help_defer_efb_copies to side(dgDeferEfbCopies),
    R.string.core_option_help_immediate_xfb to side(dgImmediateXfb),
    R.string.core_option_help_skip_duplicate_xfbs to side(dgSkipDuplicateXfbs),
    R.string.core_option_help_scaled_efb_copy to splitScene(dgScaledEfbCopy),
    R.string.core_option_help_ignore_format_changes to splitScene(dgIgnoreFormatChanges),

    // Textures.
    R.string.core_option_help_texture_cache_accuracy to
        side(dgTextureCacheAccuracy, R.string.gcwii_choice_safe to R.string.gcwii_choice_fast),
    R.string.core_option_help_gpu_texture_decoding to side(dgGpuTextureDecoding),
    R.string.core_option_help_hires_textures to split(dgHiresTextures),
    R.string.core_option_help_cache_hires_textures to side(dgCacheHiresTextures),
    R.string.core_option_help_save_texture_cache to sideScene(dgSaveTextureCache),

    // Accuracy hacks and enhancements.
    R.string.core_option_help_fast_depth to split(dgFastDepth),
    R.string.core_option_help_disable_bbox to side(dgDisableBbox),
    R.string.core_option_help_vertex_rounding to splitScene(dgVertexRounding),
    R.string.core_option_help_disable_fog to split(dgDisableFog),
    R.string.core_option_help_disable_copy_filter to splitScene(dgCopyFilter),
    R.string.core_option_help_force_true_color to splitScene(dgTrueColor),
    R.string.core_option_help_per_pixel_lighting to split(dgPerPixelLighting)
)
