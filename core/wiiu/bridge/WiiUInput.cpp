// SPDX-License-Identifier: GPL-3.0-or-later
#include "WiiUBridge.h"
#include "WiiUPadPose.h"

#include "Cafe/HW/Latte/Core/LattePerfLog.h"
#include "input/InputManager.h"
#include "input/api/Controller.h"
#include "input/emulated/ProController.h"
#include "input/emulated/VPADController.h"
#include "input/emulated/WiimoteController.h"
#include "input/motion/MotionHandler.h"

namespace emucored
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		enum class Kind
		{
			GamePad,
			Pro,
			Remote,
			Sideways,
			Nunchuk,
		};
		Kind KindOf(std::string_view name)
		{
			return name == "gamepad" ? Kind::GamePad : name == "remote" ? Kind::Remote : name == "sideways" ? Kind::Sideways
				: name == "nunchuk" ? Kind::Nunchuk : Kind::Pro;
		}
		bool IsRemote(Kind kind)
		{
			return kind != Kind::GamePad && kind != Kind::Pro;
		}

		// How a Wii Remote is held, made up from sticks and one button: a phone or gamepad cannot be pointed at a TV.
		class RemoteInHand
		{
		  public:
			void Hold(Kind kind) { *this = {}; m_kind = kind; }
			// the sticks between -1 and 1: where it points and how it is tilted
			void Aim(glm::vec2 pointer, glm::vec2 tilt, bool shake)
			{
				m_pointer = pointer;
				m_tilt = tilt;
				m_shake = shake;
			}
			const RemotePose& Now()
			{
				const auto now = Clock::now();
				const float passed = std::chrono::duration<float>(now - m_last).count();
				if (passed < 0.002f)
					return m_pose;
				m_last = now;
				const float step = std::min(passed, 0.1f);
				const bool sideways = m_kind == Kind::Sideways;
				// turned about the remote's own axes (see RemotePose): nose down, to the left, clockwise.
				// Held sideways only the steering counts, which lifts and lowers the nose.
				const glm::vec3 before = m_angles;
				const glm::vec3 wanted = sideways ? glm::vec3(-m_tilt.x * 1.05f, 0.0f, 0.0f)
					: glm::vec3(-m_pointer.y * 0.26f + m_tilt.y * 0.8f, -m_pointer.x * 0.35f, m_tilt.x * 1.05f);
				m_angles += (wanted - before) * (1.0f - std::exp(-step / 0.04f)); // a hand is not instant
				constexpr float kTurn = 2.0f * 3.14159265f;
				m_pose.speed = (m_angles - before) / step / kTurn;
				m_pose.angle = m_angles / kTurn;
				const glm::vec3 s = glm::sin(m_angles), c = glm::cos(m_angles);
				// left/right first, then the nose, then the roll
				m_pose.left = {c.y * c.z + s.y * s.x * s.z, c.x * s.z, -s.y * c.z + c.y * s.x * s.z};
				m_pose.up = {-c.y * s.z + s.y * s.x * c.z, c.x * c.z, s.y * s.z + c.y * s.x * c.z};
				m_pose.front = {s.y * c.x, -s.x, c.y * c.x};
				// what pulls it down; sideways it is held between flat and facing the player
				m_pose.acceleration = sideways ? glm::vec3(0.7071f * c.x, -0.7071f, 0.7071f * s.x)
					: glm::vec3(-m_pose.left.y, -m_pose.up.y, -m_pose.front.y);
				m_shakeTime = m_shake ? m_shakeTime + step : 0.0f;
				const float jerk = 2.5f * std::sin(m_shakeTime * kTurn * 6.0f);
				m_pose.acceleration += glm::vec3(0.0f, jerk, jerk);
				return m_pose;
			}

		  private:
			Kind m_kind = Kind::Remote;
			glm::vec2 m_pointer{}, m_tilt{};
			bool m_shake = false;
			glm::vec3 m_angles{};
			float m_shakeTime = 0.0f;
			Clock::time_point m_last{};
			RemotePose m_pose{};
		};

		constexpr float kPi = 3.14159265f;

		// nearly upright, facing the TV: Nintendo Land waits for this pose. pad_tilt=<degrees> in tuning.txt, 0 lies on a table.
		float UprightTilt()
		{
			static const float s_tilt = PerfLog::Tunable("pad_tilt", 70) * kPi / 180.0f;
			return s_tilt;
		}

		// A GamePad that a stick turns in place of the player's hands.
		class GamePadInHand
		{
		  public:
			// with the stick pressed in, left and right turn it like a steering wheel
			void Turn(glm::vec2 stick, bool wheel) { m_stick = wheel ? glm::vec3(0.0f, stick.y, stick.x) : glm::vec3(stick, 0.0f); }
			MotionSample Now()
			{
				const auto now = Clock::now();
				const float passed = std::chrono::duration<float>(now - m_last).count();
				if (passed < 0.002f)
					return m_motion.getMotionSample();
				m_last = now;
				const float step = std::min(passed, 0.1f);
				constexpr float kSpeed = 2.0f; // radians in a second at the stick's edge
				m_speed += (m_stick * glm::abs(m_stick) * kSpeed - m_speed) * (1.0f - std::exp(-step / 0.04f)); // a hand is not instant
				const glm::vec3 turn = m_pose.Turn(m_speed, step), up = m_pose.Up();
				m_motion.processMotionSample(step, turn.x, -turn.y, -turn.z, -up.x, up.y, up.z); // see AppController::Motion
				return m_motion.getMotionSample();
			}

		  private:
			glm::vec3 m_stick{}, m_speed{};
			PadPose m_pose{UprightTilt()};
			Clock::time_point m_last{};
			WiiUMotionHandler m_motion{};
		};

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

			// A GamePad always knows how it is held: games wait for that, so without a sensor it is held still before the TV.
			bool has_motion() override { return !m_remote && m_player == 0; }
			MotionSample get_motion_sample() override
			{
				std::scoped_lock lock(m_mutex);
				if (m_stickTurns)
					return m_pad.Now();
				return m_motionEnabled && m_moved ? m_motion.getMotionSample() : HeldStill().getMotionSample();
			}
			bool get_remote_pose(RemotePose& pose) override
			{
				std::scoped_lock lock(m_mutex);
				if (m_remote)
					pose = m_hand.Now();
				return m_remote;
			}

			bool has_position() override
			{
				std::scoped_lock lock(m_mutex);
				return m_remote || m_touching || Clock::now() < m_touchUntil;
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
				const glm::vec3 up = AsGamePad(accel);
				if (std::isnan(gyro[0]))
				{
					// a device with no gyroscope: only the tilt is known, from where "down" is
					const glm::vec3 now(-up.x, up.y, up.z);
					m_down = m_moved ? m_down + (now - m_down) * 0.2f : now;
					m_motion = {};
					m_motion.processMotionSample(static_cast<float>(step) * 1e-9f, 0.0f, 0.0f, 0.0f, m_down.x, m_down.y, m_down.z);
					m_moved = true;
					return;
				}
				m_moved = true;
				// the core's axes are a gamepad's in a mirror: left and right swapped, so turns about the others go the other way
				const glm::vec3 turn = AsGamePad(gyro);
				m_motion.processMotionSample(static_cast<float>(step) * 1e-9f, turn.x, -turn.y, -turn.z, -up.x, up.y, up.z);
			}
			void Become(Kind kind)
			{
				std::scoped_lock lock(m_mutex);
				m_remote = IsRemote(kind);
				m_hand.Hold(kind);
				m_motion = {};
				m_moved = false;
				m_motionTime = 0;
				m_aim = {};
				m_touch = {0.5f, 0.5f};
			}
			// A Wii Remote: the pointer follows this stick, or stays where the screen was touched last.
			void Aim(glm::vec2 pointer, glm::vec2 tilt, bool shake)
			{
				std::scoped_lock lock(m_mutex);
				if (pointer != m_aim)
					m_touch = {0.5f + 0.5f * pointer.x, 0.5f - 0.5f * pointer.y};
				m_aim = pointer;
				m_hand.Aim({m_touch.x * 2.0f - 1.0f, 1.0f - m_touch.y * 2.0f}, tilt, shake);
			}
			void EnableStick(bool enabled)
			{
				std::scoped_lock lock(m_mutex);
				if (enabled != m_stickTurns)
					m_pad = {};
				m_stickTurns = enabled;
			}
			// Returns false if the stick does not turn the GamePad.
			bool TurnGamePad(glm::vec2 stick, bool wheel)
			{
				std::scoped_lock lock(m_mutex);
				if (m_stickTurns)
					m_pad.Turn(stick, wheel);
				return m_stickTurns;
			}
			void EnableMotion(bool enabled)
			{
				std::scoped_lock lock(m_mutex);
				if (enabled && !m_motionEnabled)
				{
					m_motion = {};
					m_moved = false;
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
			// Android's y runs up the screen and z out of it. A gamepad's axes are those of one that lies on a table:
			// y out of its face, z towards the player.
			static glm::vec3 AsGamePad(const float screen[3]) { return {screen[0], screen[2], -screen[1]}; }

			static WiiUMotionHandler& HeldStill()
			{
				static WiiUMotionHandler held = [] {
					WiiUMotionHandler motion{};
					const float tilt = UprightTilt();
					for (int i = 0; i < 2; i++)
						motion.processMotionSample(0.02f, 0.0f, 0.0f, 0.0f, 0.0f, std::cos(tilt), -std::sin(tilt));
					return motion;
				}();
				return held;
			}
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
			bool m_moved = false; // the device has sent its position
			glm::vec3 m_down{};
			glm::vec2 m_touch{}, m_aim{};
			RemoteInHand m_hand;
			GamePadInHand m_pad;
			bool m_stickTurns = false;
			bool m_touching = false;
			Clock::time_point m_touchUntil{};
			std::atomic_bool m_remote = false, m_motionEnabled = false, m_rumbleEnabled = true;
			std::atomic_int m_strength = 0;
		};

		struct Player
		{
			std::shared_ptr<AppController> app;
			EmulatedControllerPtr emulated;
			uint32_t buttons = 0;
			Kind kind = Kind::Pro;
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
		// C and Z of a Nunchuk are L and R, as in Wii games; ZR shakes the remote (see SetPad)
		constexpr uint64 kRemote[] = {
			WiimoteController::kButtonId_A, WiimoteController::kButtonId_B, WiimoteController::kButtonId_1, WiimoteController::kButtonId_2,
			WiimoteController::kButtonId_Nunchuck_C, WiimoteController::kButtonId_Nunchuck_Z, WiimoteController::kButtonId_None, WiimoteController::kButtonId_None,
			WiimoteController::kButtonId_Plus, WiimoteController::kButtonId_Minus, WiimoteController::kButtonId_Home,
			WiimoteController::kButtonId_Up, WiimoteController::kButtonId_Down, WiimoteController::kButtonId_Left, WiimoteController::kButtonId_Right,
			WiimoteController::kButtonId_None, WiimoteController::kButtonId_None, WiimoteController::kButtonId_None};
		// Held sideways the player's up is the remote's right, and 1 and 2 are the main buttons.
		constexpr uint64 kSideways[] = {
			WiimoteController::kButtonId_2, WiimoteController::kButtonId_1, WiimoteController::kButtonId_A, WiimoteController::kButtonId_B,
			WiimoteController::kButtonId_None, WiimoteController::kButtonId_None, WiimoteController::kButtonId_None, WiimoteController::kButtonId_None,
			WiimoteController::kButtonId_Plus, WiimoteController::kButtonId_Minus, WiimoteController::kButtonId_Home,
			WiimoteController::kButtonId_Right, WiimoteController::kButtonId_Left, WiimoteController::kButtonId_Up, WiimoteController::kButtonId_Down,
			WiimoteController::kButtonId_None, WiimoteController::kButtonId_None, WiimoteController::kButtonId_None};
		constexpr uint32_t kShakeBit = 1u << 7; // ZR
		constexpr uint32_t kStickRBit = 1u << 16;
		static_assert(std::size(kGamePad) == std::size(kProPad) && std::size(kGamePad) == std::size(kRemote) && std::size(kGamePad) == std::size(kSideways));

		void Connect(int index, Kind kind)
		{
			auto& player = s_players[index];
			if (!player.app)
				player.app = std::make_shared<AppController>(index);
			auto& manager = InputManager::instance();
			manager.delete_controller(index);
			player.app->Become(kind);
			player.kind = kind;
			player.emulated = manager.set_controller(index, kind == Kind::GamePad ? EmulatedController::Type::VPAD
				: kind == Kind::Pro ? EmulatedController::Type::Pro : EmulatedController::Type::Wiimote, player.app);
			// motion-controlled games of this console ask for a remote with MotionPlus
			if (IsRemote(kind) && player.emulated)
				static_cast<WiimoteController&>(*player.emulated).set_device_type(kind == Kind::Nunchuk ? kWAPDevMPLSFreeStyle : kWAPDevMPLS);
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
		Connect(0, KindOf(OptionValue("controller")));
		s_players[0].app->EnableMotion(OptionValue("motion") == "true");
		s_players[0].app->EnableStick(OptionValue("motion_stick") == "true");
		s_players[0].app->EnableRumble(OptionValue("rumble") == "true");
	}

	void SetControllers()
	{
		std::scoped_lock lock(s_mutex);
		for (int i = 0; i < kPlayers; i++)
			if (const auto kind = KindOf(OptionValue(i == 0 ? "controller" : "other_controllers")); s_players[i].emulated && s_players[i].kind != kind)
				Connect(i, kind);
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
			// the other players join with their first press
			if (buttons == 0)
				return;
			Connect(index, KindOf(OptionValue("other_controllers")));
			player.app->EnableRumble(OptionValue("rumble") == "true");
			if (!player.emulated)
				return;
		}
		auto& pad = *player.emulated;
		const Kind kind = player.kind;
		if (kind == Kind::GamePad && player.app->TurnGamePad({Axis(rx), Axis(ry)}, buttons & kStickRBit))
		{
			rx = ry = 0.0f; // the game gets neither the stick nor its button
			buttons &= ~kStickRBit;
		}
		const auto& ids = kind == Kind::GamePad ? kGamePad : kind == Kind::Pro ? kProPad : kind == Kind::Sideways ? kSideways : kRemote;
		for (uint32_t changed = buttons ^ player.buttons, bit = 0; bit < std::size(kGamePad); bit++)
		{
			if ((changed >> bit & 1) && ids[bit] != 0)
				pad.setButtonValue(ids[bit], buttons >> bit & 1);
		}
		player.buttons = buttons;
		lx = Axis(lx), ly = Axis(ly), rx = Axis(rx), ry = Axis(ry);
		if (IsRemote(kind))
		{
			using P = WiimoteController;
			if (kind == Kind::Nunchuk)
				Stick(pad, P::kButtonId_Nunchuck_Up, P::kButtonId_Nunchuck_Down, P::kButtonId_Nunchuck_Left, P::kButtonId_Nunchuck_Right, lx, ly);
			player.app->Aim({rx, ry}, kind == Kind::Nunchuk ? glm::vec2() : glm::vec2(lx, ly), buttons & kShakeBit);
		}
		else if (kind == Kind::GamePad)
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

	void SetMotionStick(bool enabled)
	{
		std::scoped_lock lock(s_mutex);
		if (s_players[0].app)
			s_players[0].app->EnableStick(enabled);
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
