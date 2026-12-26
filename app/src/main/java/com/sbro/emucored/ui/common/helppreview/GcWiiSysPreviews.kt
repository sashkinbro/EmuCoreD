// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.common.helppreview

import com.sbro.emucored.R

/**
 * Help previews for the ECD (GameCube / Wii) CPU, DSP, audio and system options. The drawers live in
 * GcWiiSysPreviewsCpu.kt and GcWiiSysPreviewsAudio.kt; shared pieces in GcWiiSysPreviewsKit.kt.
 * cpu_backend is shared with the N64 core and volume with the GBA core: their drawings are console-neutral.
 */
internal val gcWiiSysPreviews: List<Pair<Int, CustomPreview>> by lazy {
    val offOn = R.string.help_preview_off to R.string.help_preview_on
    val lessMore = R.string.help_preview_less to R.string.help_preview_more
    val side = PreviewLayout.SideBySide
    fun diagram(drawer: PreviewDrawer) = CustomPreview(drawer, layout = side, labels = offOn)
    listOf(
        // CPU accuracy.
        R.string.core_option_help_accurate_cpu_cache to diagram(dsyCpuCache),
        R.string.core_option_help_accurate_fmadds to diagram(dsyFmadds),
        R.string.core_option_help_accurate_nans to diagram(dsyNans),
        R.string.core_option_help_fprf to diagram(dsyFprf),
        R.string.core_option_help_mmu to diagram(dsyMmu),
        R.string.core_option_help_fastmem to diagram(dsyFastmem),
        R.string.core_option_help_dual_core to diagram(dsyDualCore),
        // CPU speed, on the game itself.
        R.string.core_option_help_cpu_backend to CustomPreview(dsyCpuBackend, usesScene = true, labelText = PreviewLabelText {
            it.getString(R.string.core_option_interpreter) to "JIT"
        }),
        R.string.core_option_help_cpu_clock to CustomPreview(dsyCpuClock, usesScene = true, labels = lessMore),
        R.string.core_option_help_speed to CustomPreview(dsySpeed, usesScene = true, labels = lessMore),
        // The disc: the same thing as the strict / fast disc timing drawing.
        R.string.core_option_help_fast_disc to fastCdvdPreview.labeled(labels = offOn),
        // DSP.
        R.string.core_option_help_dsp_hle to diagram(dsyDspHle),
        R.string.core_option_help_dsp_jit to diagram(dsyDspJit),
        R.string.core_option_help_dsp_thread to diagram(dsyDspThread),
        // Audio output.
        R.string.core_option_help_audio_backend to CustomPreview(dsyAudioBackend, layout = side, labelText = previewTexts("aaudio", "opensles")),
        R.string.core_option_help_volume to CustomPreview(dsyVolume, layout = side, labels = lessMore),
        R.string.core_option_help_audio_buffer_size to CustomPreview(dsyBufferSize, layout = side, labelText = previewTexts("30 ms", "150 ms")),
        R.string.core_option_help_audio_preserve_pitch to diagram(dsyPreservePitch),
        R.string.core_option_help_audio_fill_gaps to diagram(dsyFillGaps),
        // System.
        R.string.core_option_help_gc_language to CustomPreview(dsyGcLanguage, layout = side,
            labels = R.string.gcwii_choice_english to R.string.gcwii_choice_german),
        R.string.core_option_help_wii_profile to CustomPreview(dsyWiiProfile, layout = side,
            labelText = previewTexts("Wii Remote", "Wii Remote + Nunchuk · Wii Classic Controller")),
        R.string.core_option_help_wii_motion to CustomPreview(dsyWiiMotion, layout = side,
            labels = R.string.wii_shake to R.string.core_option_wii_motion_tilt),
        R.string.core_option_help_n64_pak to CustomPreview(dsyN64Pak, layout = side,
            labelText = previewTexts("Controller Pak", "Rumble Pak")),
        R.string.core_option_help_wii_speaker to CustomPreview(dsyWiiSpeaker, usesScene = true, layout = side, labels = offOn)
    )
}
