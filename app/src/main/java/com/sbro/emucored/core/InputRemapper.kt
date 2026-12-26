// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.core

import com.sbro.emucored.data.InputRemapProfile
import com.sbro.emucored.data.PadKeys
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch

/**
 * Sits between every local input source and the core: rewrites which pad key a press reaches
 * (swaps, remap table, D-pad <-> stick), then applies toggle, turbo, the walk modifier and the
 * trigger dead zone. Each (pad, source) keeps its own state so a touch press and a gamepad press
 * of the same button never release each other.
 *
 * Inputs are reduced to one value per output key: several inputs mapped onto the same game button
 * (for example L1 and a remapped R1) hold it until the last of them is released.
 */
object InputRemapper {

    /** Emits one already-remapped event to the core. */
    fun interface Sink {
        fun emit(padIndex: Int, key: Int, range: Int, pressed: Boolean, source: Int)
    }

    const val SOURCE_DIRECT = -1

    /**
     * One (pad, source). Everything is indexed by key, so an event allocates nothing. A value packs
     * the travel and the pressed flag: `range shl 1 or pressed`, 0 when released.
     */
    private class ChannelState(val pad: Int, val source: Int) {
        /** Whether an input is down or tilted at all, even below what its target reacts to. */
        val held = BooleanArray(KEY_COUNT)
        /** Where a held input goes, [PadKeys.NONE] for a disabled one, and what it gives there. */
        val targets = IntArray(KEY_COUNT)
        val values = IntArray(KEY_COUNT)
        /** What the core was last told about each target. */
        val emitted = IntArray(KEY_COUNT)
        val latched = BooleanArray(KEY_COUNT)
        var walkHeld = false
    }

    /** Key and value pairs of one event, sent once the lock is released. */
    private class Output {
        val events = IntArray(OUTPUT_LIMIT * 2)
        var size = 0
        fun add(key: Int, value: Int) {
            events[size++] = key
            events[size++] = value
        }
    }

    private val lock = Any()
    private val channels = ArrayList<ChannelState>()
    private val outputs = ThreadLocal.withInitial(::Output)
    private val turboScope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    private var turboJob: Job? = null
    private var turboPhase = true

    @Volatile
    private var profile = InputRemapProfile()
    /** Comparing a profile with the default one builds a profile, too much for every event. */
    @Volatile
    private var profileIsDefault = true
    @Volatile
    private var keyMap: IntArray = identityMap()
    @Volatile
    var sink: Sink? = null
    @Volatile
    private var walkActive = false

    val activeProfile: InputRemapProfile get() = profile

    fun setProfile(next: InputRemapProfile) {
        val sanitized = next.sanitized()
        if (sanitized == profile) return
        val toRelease = synchronized(lock) {
            // Release everything first: a changed mapping must not strand a held target.
            val pending = releaseAllLocked()
            profile = sanitized
            profileIsDefault = sanitized.isDefault
            keyMap = identityMap().also { map -> buildKeyMap(sanitized).forEach { (from, to) -> map[from] = to } }
            pending
        }
        toRelease.forEach { (channel, key) -> sink?.emit(channel.pad, key, 0, false, channel.source) }
    }

    /** Clears state for one pad (and one source, or every source when [source] is null). */
    fun reset(padIndex: Int? = null, source: Int? = null) {
        synchronized(lock) {
            channels.removeAll { (padIndex == null || it.pad == padIndex) && (source == null || it.source == source) }
            walkActive = channels.any { it.walkHeld }
            updateTurboLocked()
        }
    }

    /** Whether moves of this stick have to come through [process]; otherwise they may go to the core whole. */
    fun handlesStick(right: Boolean): Boolean = !profileIsDefault || (walkActive && !right)

    /** Returns false when the profile is empty, so callers can forward the event untouched. */
    fun process(padIndex: Int, key: Int, range: Int, pressed: Boolean, source: Int): Boolean {
        val isDefault = profileIsDefault
        // With no profile only the walk modifier needs the remapper, and it only touches the left stick.
        if (isDefault && key != PadKeys.WALK && (!walkActive || !isLeftStick(key))) return false
        if (key !in 0 until KEY_COUNT) return false
        val out = outputs.get()!!
        out.size = 0
        synchronized(lock) {
            val current = profile
            val state = channelLocked(padIndex, source)
            if (key == PadKeys.WALK) {
                if (state.walkHeld != pressed) {
                    state.walkHeld = pressed
                    for (target in LEFT_STICK) recomputeLocked(state, target, current, out)
                    walkActive = channels.any { it.walkHeld }
                    // With no profile and no walk left anywhere, sticks go straight to the core again: drop
                    // every channel's bookkeeping (other sources were routed here only because of walk).
                    if (!walkActive && profileIsDefault) channels.clear()
                }
            } else {
                var value = pack(range, pressed)
                if (key == PadKeys.L2 || key == PadKeys.R2) value = shapeTrigger(value, current)
                val target = keyMap[key]
                val wasHeld = state.held[key]
                val previousTarget = state.targets[key]
                if (!wasHeld && !pressed && range <= 0 && state.emitted[key] == RELEASED) {
                    // A release for an input this channel never saw pressed: it was held while it still
                    // went straight to the core (no profile yet, or before a profile change). Release
                    // the raw key too so the core cannot keep it held.
                    out.add(key, RELEASED)
                }
                if (wasHeld && previousTarget != target) {
                    state.held[key] = false
                    if (previousTarget != PadKeys.NONE) recomputeLocked(state, previousTarget, current, out)
                }
                val isHeld = value != RELEASED
                if (target != PadKeys.NONE) {
                    val wasPressed = wasHeld && previousTarget == target && isPressed(state.values[key])
                    // Edges are taken after conversion: a stick only "presses" a button past half tilt,
                    // so small stick movements must not flip a toggled button.
                    val converted = convert(key, target, value)
                    if (isPressed(converted) && !wasPressed && !isStick(target) && target in current.toggleKeys) {
                        state.latched[target] = !state.latched[target]
                    }
                    // Held by the raw value so a stick resting below half tilt is still known here.
                    state.held[key] = isHeld
                    state.targets[key] = target
                    state.values[key] = converted
                    recomputeLocked(state, target, current, out)
                } else {
                    // Disabled button: remember it is held so its release is consumed as well.
                    state.held[key] = isHeld
                    state.targets[key] = target
                    state.values[key] = value
                }
            }
            updateTurboLocked()
        }
        val target = sink ?: return true
        for (i in 0 until out.size step 2) {
            val value = out.events[i + 1]
            target.emit(padIndex, out.events[i], rangeOf(value), isPressed(value), source)
        }
        return true
    }

    private fun channelLocked(pad: Int, source: Int): ChannelState {
        for (i in channels.indices) channels[i].let { if (it.pad == pad && it.source == source) return it }
        return ChannelState(pad, source).also(channels::add)
    }

    private fun shapeTrigger(value: Int, p: InputRemapProfile): Int {
        val range = rangeOf(value)
        if (range <= 0) return value // digital press or release
        val threshold = p.triggerDeadzonePercent * 255 / 100
        if (range <= threshold) return RELEASED
        if (p.digitalTriggers) return pack(255, true)
        if (threshold == 0) return value
        return pack(((range - threshold) * 255f / (255 - threshold)).toInt().coerceIn(1, 255), true)
    }

    /** Converts a value between digital buttons and analog stick directions. */
    private fun convert(from: Int, to: Int, value: Int): Int {
        val fromStick = isStick(from)
        val toStick = isStick(to)
        return when {
            !fromStick && toStick -> if (isPressed(value)) pack(rangeOf(value).takeIf { it > 0 } ?: 255, true) else RELEASED
            // Digital buttons travel as range 0, like every touch and gamepad button press.
            fromStick && !toStick -> if (rangeOf(value) >= STICK_TO_BUTTON_THRESHOLD) pack(0, true) else RELEASED
            else -> value
        }
    }

    /** Adds the merged value of a target to [out] when it differs from what the core already has. */
    private fun recomputeLocked(state: ChannelState, target: Int, p: InputRemapProfile, out: Output) {
        val stick = isStick(target)
        var pressed = false
        var range = 0
        for (key in 0 until KEY_COUNT) {
            if (!state.held[key] || state.targets[key] != target) continue
            pressed = pressed || isPressed(state.values[key])
            range = maxOf(range, rangeOf(state.values[key]))
        }
        if (!stick && target in p.toggleKeys) {
            // A latched button is a digital hold: releasing the physical input must not resend it.
            pressed = state.latched[target]
            range = 0
        }
        if (state.walkHeld && range > 0 && isLeftStick(target)) {
            range = (range * p.walkPercent / 100).coerceAtLeast(1)
        }
        if (pressed && !turboPhase && target in p.turboKeys) {
            pressed = false
            range = 0
        }
        val next = pack(range, pressed || range > 0 && stick)
        if (next == state.emitted[target]) return
        state.emitted[target] = next
        out.add(target, next)
    }

    private fun turboHeldLocked(): Boolean {
        val turbo = profile.turboKeys
        if (turbo.isEmpty()) return false
        for (i in channels.indices) {
            val state = channels[i]
            for (key in 0 until KEY_COUNT) {
                if (state.latched[key] && key in turbo) return true
                if (state.held[key] && isPressed(state.values[key]) && state.targets[key] in turbo) return true
            }
        }
        return false
    }

    private fun updateTurboLocked() {
        val needed = turboHeldLocked()
        if (needed && turboJob?.isActive != true) {
            turboJob = turboScope.launch { runTurbo() }
        } else if (!needed && turboJob != null) {
            turboJob?.cancel()
            turboJob = null
            turboPhase = true
        }
    }

    private suspend fun runTurbo() {
        while (isActiveCompat()) {
            val halfPeriod = (500L / profile.turboRateHz.coerceAtLeast(1)).coerceAtLeast(8L)
            delay(halfPeriod)
            val changed = synchronized(lock) {
                turboPhase = !turboPhase
                val p = profile
                channels.map { state ->
                    state to Output().also { out -> p.turboKeys.forEach { recomputeLocked(state, it, p, out) } }
                }
            }
            val target = sink ?: continue
            for ((state, out) in changed) {
                for (i in 0 until out.size step 2) {
                    val value = out.events[i + 1]
                    target.emit(state.pad, out.events[i], rangeOf(value), isPressed(value), state.source)
                }
            }
        }
    }

    private suspend fun isActiveCompat(): Boolean = kotlin.coroutines.coroutineContext.isActive

    private fun releaseAllLocked(): List<Pair<ChannelState, Int>> {
        val released = channels.flatMap { state ->
            (0 until KEY_COUNT).filter { state.emitted[it] != RELEASED }.map { state to it }
        }
        channels.clear()
        walkActive = false
        turboJob?.cancel()
        turboJob = null
        turboPhase = true
        return released
    }

    internal fun buildKeyMap(p: InputRemapProfile): Map<Int, Int> {
        val map = HashMap<Int, Int>()
        fun swap(a: Int, b: Int) {
            val ta = map[a] ?: a
            val tb = map[b] ?: b
            map[a] = tb
            map[b] = ta
        }
        if (p.swapConfirm) swap(PadKeys.A, PadKeys.B)
        if (p.swapShoulders) {
            swap(PadKeys.L, PadKeys.ZL)
            swap(PadKeys.R, PadKeys.ZR)
        }
        if (p.swapSticks) {
            PadKeys.LEFT_STICK.zip(PadKeys.RIGHT_STICK).forEach { (l, r) -> swap(l, r) }
        }
        // Both conversions name the physical control: the D-pad drives the game's left stick, and the
        // physical left stick drives the D-pad even when the sticks are swapped (the right stick then
        // still becomes the game's left stick).
        if (p.dpadAsLeftStick) PadKeys.DPAD.zip(PadKeys.LEFT_STICK).forEach { (d, s) -> map[d] = s }
        if (p.leftStickAsDpad) PadKeys.LEFT_STICK.zip(PadKeys.DPAD).forEach { (s, d) -> map[s] = d }
        map.putAll(p.buttonRemap)
        return map.filter { (k, v) -> k != v }
    }

    private fun identityMap() = IntArray(KEY_COUNT) { it }
    private fun pack(range: Int, pressed: Boolean): Int = (range.coerceAtLeast(0) shl 1) or (if (pressed) 1 else 0)
    private fun rangeOf(value: Int): Int = value shr 1
    private fun isPressed(value: Int): Boolean = value and 1 != 0
    private fun isLeftStick(key: Int): Boolean = key in PadKeys.LEFT_STICK_UP..PadKeys.LEFT_STICK_LEFT
    private fun isStick(key: Int): Boolean = isLeftStick(key) || key in PadKeys.RIGHT_STICK_UP..PadKeys.RIGHT_STICK_LEFT

    private val LEFT_STICK = PadKeys.LEFT_STICK.toIntArray()
    private const val RELEASED = 0
    /** Above every [PadKeys] code. */
    private const val KEY_COUNT = 160
    /** Targets one event or one turbo step can change: turbo covers at most every button. */
    private const val OUTPUT_LIMIT = 16
    /** Half tilt is the conventional digital threshold for a stick mapped onto a button. */
    private const val STICK_TO_BUTTON_THRESHOLD = 128
}
