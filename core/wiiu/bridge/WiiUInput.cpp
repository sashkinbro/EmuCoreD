// SPDX-License-Identifier: GPL-3.0-or-later
#include "WiiUBridge.h"

#include "input/InputManager.h"
#include "input/api/Controller.h"
#include "input/emulated/ProController.h"
#include "input/emulated/VPADController.h"
#include "input/motion/MotionHandler.h"

namespace emucored
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		// What the app sends for one player. Buttons and sticks go straight to the emulated controller; this carries what
		// the core only takes from a host controller: touch, motion and rumble.
		class AppController : public ControllerBase
		{
		  public:
			explicit AppController(int player)
				: ControllerBase(fmt::format("emucored{}", player), "EmuCoreD"), m_player(player)
			{
				auto settings = get_settings();
				settings.rumble = 1.0f;
				settings.motion = true;
				set_settings(settings);
			}
			std::string_view api_name() const override { return "Device"; }
			InputAPI::Type api() const override { return InputAPI::Device; }
			bool is_connected() override { return true; }
			ControllerState raw_state() override { return {}; }

			bool has_rumble() override { return true; }
			void start_rumble() override { Rumble(255); }
			void stop_rumble() override { Rumble(0); }

			bool has_motion() override { return m_player == 0 && m_motionEnabled; }
			MotionSample get_motion_sample() override
			{
				std::scoped_lock lock(m_mutex);
				return m_motion.getMotionSample();
			}

			bool has_position() override
			{
				std::scoped_lock lock(m_mutex);
				return m_touching || Clock::now() < m_touchUntil;
			}
			glm::vec2 get_position() override
			{
				std::scoped_lock lock(m_mutex);
				return m_touch;
			}
			glm::vec2 get_prev_position() override { return get_position(); }

			void Touch(float x, float y, bool down)
			{
				std::scoped_lock lock(m_mutex);
				if (down)
				{
					m_touch = {std::clamp(x, 0.0f, 1.0f), std::clamp(y, 0.0f, 1.0f)};
					// a game that runs at 20 fps must still see the shortest tap
					if (!m_touching)
						m_touchUntil = Clock::now() + std::chrono::milliseconds(70);
				}
				m_touching = down;
			}
			void Motion(int64_t timeNs, const float gyro[3], const float accel[3])
			{
				std::scoped_lock lock(m_mutex);
				const int64_t step = timeNs - m_motionTime;
				m_motionTime = timeNs;
				if (step <= 0 || step > 1'000'000'000)
					return; // the first sample, or a gap after a pause
				m_motion.processMotionSample(static_cast<float>(step) * 1e-9f, gyro[0], gyro[1], gyro[2], accel[0], accel[1], accel[2]);
			}
			void EnableMotion(bool enabled)
			{
				std::scoped_lock lock(m_mutex);
				if (enabled && !m_motionEnabled)
				{
					m_motion = {};
					m_motionTime = 0;
				}
				m_motionEnabled = enabled;
			}
			void EnableRumble(bool enabled)
			{
				m_rumbleEnabled = enabled;
				if (!enabled)
					Rumble(0);
			}

		  private:
			void Rumble(int strength)
			{
				if (!m_rumbleEnabled)
					strength = 0;
				if (m_strength.exchange(strength) != strength)
					PostEvent(Event::Rumble, m_player, strength);
			}
			const int m_player;
			std::mutex m_mutex;
			WiiUMotionHandler m_motion{};
			int64_t m_motionTime = 0;
			glm::vec2 m_touch{};
			bool m_touching = false;
			Clock::time_point m_touchUntil{};
			std::atomic_bool m_motionEnabled = false, m_rumbleEnabled = true;
			std::atomic_int m_strength = 0;
		};

		struct Player
		{
			std::shared_ptr<AppController> app;
			EmulatedControllerPtr emulated;
			uint32_t buttons = 0;
		};
		std::mutex s_mutex;
		std::array<Player, kPlayers> s_players;

		// The order of WiiUPad's bits in Kotlin.
		constexpr uint64 kGamePad[] = {
			VPADController::kButtonId_A, VPADController::kButtonId_B, VPADController::kButtonId_X, VPADController::kButtonId_Y,
			VPADController::kButtonId_L, VPADController::kButtonId_R, VPADController::kButtonId_ZL, VPADController::kButtonId_ZR,
			VPADController::kButtonId_Plus, VPADController::kButtonId_Minus, VPADController::kButtonId_Home,
			VPADController::kButtonId_Up, VPADController::kButtonId_Down, VPADController::kButtonId_Left, VPADController::kButtonId_Right,
			VPADController::kButtonId_StickL, VPADController::kButtonId_StickR, VPADController::kButtonId_Mic};
		constexpr uint64 kProPad[] = {
			ProController::kButtonId_A, ProController::kButtonId_B, ProController::kButtonId_X, ProController::kButtonId_Y,
			ProController::kButtonId_L, ProController::kButtonId_R, ProController::kButtonId_ZL, ProController::kButtonId_ZR,
			ProController::kButtonId_Plus, ProController::kButtonId_Minus, ProController::kButtonId_Home,
			ProController::kButtonId_Up, ProController::kButtonId_Down, ProController::kButtonId_Left, ProController::kButtonId_Right,
			ProController::kButtonId_StickL, ProController::kButtonId_StickR, ProController::kButtonId_None};
		static_assert(std::size(kGamePad) == std::size(kProPad));

		void Connect(int index, bool gamePad)
		{
			auto& player = s_players[index];
			if (!player.app)
				player.app = std::make_shared<AppController>(index);
			auto& manager = InputManager::instance();
			manager.delete_controller(index);
			player.emulated = manager.set_controller(index, gamePad ? EmulatedController::Type::VPAD : EmulatedController::Type::Pro, player.app);
			player.buttons = 0;
		}

		void Stick(EmulatedController& pad, uint64 up, uint64 down, uint64 left, uint64 right, float x, float y)
		{
			pad.setAxisValue(up, std::max(y, 0.0f));
			pad.setAxisValue(down, std::max(-y, 0.0f));
			pad.setAxisValue(left, std::max(-x, 0.0f));
			pad.setAxisValue(right, std::max(x, 0.0f));
		}
		float Axis(float value)
		{
			return std::isfinite(value) ? std::clamp(value, -1.0f, 1.0f) : 0.0f;
		}
	} // namespace

	void InitInput()
	{
		std::scoped_lock lock(s_mutex);
		// drop whatever controller files of the core were found on disk
		for (size_t i = 0; i < InputManager::kMaxController; i++)
			InputManager::instance().delete_controller(i);
		Connect(0, OptionValue("controller") != "pro");
		s_players[0].app->EnableMotion(OptionValue("motion") == "true");
		s_players[0].app->EnableRumble(OptionValue("rumble") == "true");
	}

	void SetFirstController(bool gamePad)
	{
		std::scoped_lock lock(s_mutex);
		if (s_players[0].app)
			Connect(0, gamePad);
	}

	void SetPad(int index, uint32_t buttons, float lx, float ly, float rx, float ry)
	{
		if (index < 0 || index >= kPlayers)
			return;
		std::scoped_lock lock(s_mutex);
		if (!s_players[0].app)
			return; // no game yet
		auto& player = s_players[index];
		if (!player.emulated)
		{
			// the other players join with their first press, as Pro Controllers
			if (buttons == 0)
				return;
			Connect(index, false);
			player.app->EnableRumble(OptionValue("rumble") == "true");
			if (!player.emulated)
				return;
		}
		auto& pad = *player.emulated;
		const bool gamePad = pad.type() == EmulatedController::Type::VPAD;
		const auto& ids = gamePad ? kGamePad : kProPad;
		for (uint32_t changed = buttons ^ player.buttons, bit = 0; bit < std::size(kGamePad); bit++)
		{
			if ((changed >> bit & 1) && ids[bit] != 0)
				pad.setButtonValue(ids[bit], buttons >> bit & 1);
		}
		player.buttons = buttons;
		lx = Axis(lx), ly = Axis(ly), rx = Axis(rx), ry = Axis(ry);
		if (gamePad)
		{
			using P = VPADController;
			Stick(pad, P::kButtonId_StickL_Up, P::kButtonId_StickL_Down, P::kButtonId_StickL_Left, P::kButtonId_StickL_Right, lx, ly);
			Stick(pad, P::kButtonId_StickR_Up, P::kButtonId_StickR_Down, P::kButtonId_StickR_Left, P::kButtonId_StickR_Right, rx, ry);
		}
		else
		{
			using P = ProController;
			Stick(pad, P::kButtonId_StickL_Up, P::kButtonId_StickL_Down, P::kButtonId_StickL_Left, P::kButtonId_StickL_Right, lx, ly);
			Stick(pad, P::kButtonId_StickR_Up, P::kButtonId_StickR_Down, P::kButtonId_StickR_Left, P::kButtonId_StickR_Right, rx, ry);
		}
	}

	void SetTouch(float x, float y, bool down)
	{
		if (!std::isfinite(x) || !std::isfinite(y))
			return;
		std::scoped_lock lock(s_mutex);
		if (s_players[0].app)
			s_players[0].app->Touch(x, y, down);
	}

	void SetMotion(int64_t timeNs, const float gyro[3], const float accel[3])
	{
		std::scoped_lock lock(s_mutex);
		if (s_players[0].app)
			s_players[0].app->Motion(timeNs, gyro, accel);
	}

	void SetMotionEnabled(bool enabled)
	{
		std::scoped_lock lock(s_mutex);
		if (s_players[0].app)
			s_players[0].app->EnableMotion(enabled);
	}

	void SetRumbleEnabled(bool enabled)
	{
		std::scoped_lock lock(s_mutex);
		for (auto& player : s_players)
			if (player.app)
				player.app->EnableRumble(enabled);
	}

	void ResetInput()
	{
		for (int i = 0; i < kPlayers; i++)
			SetPad(i, 0, 0, 0, 0, 0);
		SetTouch(0, 0, false);
	}
} // namespace emucored
