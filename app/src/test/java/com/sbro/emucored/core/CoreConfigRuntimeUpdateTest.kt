package com.sbro.emucored.core

import android.app.Application
import com.sbro.emucored.data.DisplayCrop
import org.junit.Assert.assertEquals
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = Application::class)
class CoreConfigRuntimeUpdateTest {
    private val launch = CoreConfig.Values(
        renderer = 14, resolutionFactor = 1f, aspectRatio = 1, displayCrop = DisplayCrop(),
        audioVolume = 100, audioFastForwardVolume = 100, audioMuted = false, audioOutputLatencyMs = 20,
        audioMinimalOutputLatency = false, frameSkip = 0, frameLimitEnabled = true, vSyncEnabled = false,
        fastForwardSpeed = 2f, customTextures = false, cheatsEnabled = false, performanceOverlay = false,
        mediatekAngleOpenGl = false
    )

    @Before fun start() = CoreConfig.apply(launch)

    @Test fun aChangeInTheGameKeepsTheEarlierOnes() {
        CoreConfig.setShaderChain(true, "/shaders/crt.slangp")
        CoreConfig.remember { it.copy(layoutOption = 1) }
        CoreConfig.update { it.copy(resolutionFactor = 3f) }
        CoreConfig.update { it.copy(aspectRatio = 2) }
        CoreConfig.update { it.copy(frameLimitEnabled = false) }

        assertEquals(
            launch.copy(
                resolutionFactor = 3f, aspectRatio = 2, frameLimitEnabled = false, layoutOption = 1,
                shaderChainEnabled = true, shaderChainPreset = "/shaders/crt.slangp"
            ),
            CoreConfig.currentValues()
        )
        assertEquals("/shaders/crt.slangp", CoreConfig.shaderChainPresetPath())
    }
}
