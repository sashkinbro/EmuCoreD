// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored

import android.content.res.Configuration
import com.sbro.emucored.ui.theme.isDark
import com.sbro.emucored.data.theme.ThemePackageRepository
import android.annotation.SuppressLint
import android.content.Context
import android.content.pm.ActivityInfo
import android.graphics.Color
import android.os.Build
import android.os.Bundle
import android.util.Log
import android.view.KeyEvent
import android.view.MotionEvent
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import androidx.core.splashscreen.SplashScreen.Companion.installSplashScreen
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import com.sbro.emucored.core.AppLocaleManager
import com.sbro.emucored.core.AppMotion
import com.sbro.emucored.core.InterfaceScale
import com.sbro.emucored.core.EmulatorBridge
import com.sbro.emucored.core.GamepadManager
import com.sbro.emucored.core.KeyboardMouseManager
import com.sbro.emucored.core.NativeApp
import com.sbro.emucored.core.PlayInAppReviewManager
import com.sbro.emucored.core.LocalTvUiEnvironment
import com.sbro.emucored.core.TvInterfaceMode
import com.sbro.emucored.core.TvUiPolicy
import com.sbro.emucored.core.UiSoundManager
import com.sbro.emucored.data.AppPreferences
import com.sbro.emucored.data.AppFontChoice
import com.sbro.emucored.data.CustomFontRepository
import com.sbro.emucored.data.CustomThemeConfig
import com.sbro.emucored.navigation.AppNavigation
import com.sbro.emucored.nintendoui.NintendoShellHost
import com.sbro.emucored.ui.common.GamepadUiInputRouter
import com.sbro.emucored.ui.theme.EmuCoreDTheme
import com.sbro.emucored.ui.theme.ThemeMode
import kotlinx.coroutines.delay
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.drop
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlin.time.Duration.Companion.milliseconds

private const val TAG = "MainActivity"
private const val IN_APP_REVIEW_HOME_SETTLE_DELAY_MS = 750L

open class MainActivity : ComponentActivity() {
    protected open val launchedFromTv: Boolean = false
    private var appliedLanguageTag: String? = null
    @Volatile
    private var keepSplashVisible = true
    private var launchIntentVersion by mutableIntStateOf(0)
    private var restoredFromSavedState = false
    private var reviewRequestInFlight = false
    private var reviewRetryAfterResumeScheduled = false
    private var appliedDarkTheme = true
    private var tvUiEnabled = false
    /** The window as Android describes it, without [InterfaceScale]. */
    private var windowConfiguration = Configuration()
    private var currentOrientationLock: Int = AppPreferences.ORIENTATION_LOCK_AUTO
    private val orientationOverrides = LinkedHashMap<String, Int>()
    private val pendingOrientationClears = HashMap<String, Runnable>()
    private var lastAppliedOrientation: Int = ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
    // Matches android:screenOrientation="landscape" of TvActivity in the manifest.
    private val tvBaseOrientation: Int = ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE

    override fun attachBaseContext(newBase: Context) {
        windowConfiguration = Configuration(newBase.resources.configuration)
        super.attachBaseContext(InterfaceScale.wrap(AppLocaleManager.wrap(newBase), AppPreferences(newBase).getInterfaceScaleSync()))
    }

    private fun resolveAndApplyOrientation() {
        val override = orientationOverrides.values.lastOrNull()
        val target = if (launchedFromTv) {
            // TV keeps its manifest orientation unless a screen (emulation) explicitly asks.
            override ?: tvBaseOrientation
        } else {
            override ?: when (currentOrientationLock) {
                AppPreferences.ORIENTATION_LOCK_PORTRAIT -> ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
                AppPreferences.ORIENTATION_LOCK_LANDSCAPE -> ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE
                else -> ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
            }
        }
        requestedOrientation = target
        lastAppliedOrientation = target
    }

    private fun applyOrientationLock(lock: Int) {
        currentOrientationLock = lock
        resolveAndApplyOrientation()
    }

    fun setOrientationOverride(token: String, orientation: Int) {
        pendingOrientationClears.remove(token)?.let { window.decorView.removeCallbacks(it) }
        orientationOverrides[token] = orientation
        resolveAndApplyOrientation()
    }

    /** Releases an orientation override at once: its screen was closed and nothing takes over. */
    fun clearOrientationOverride(token: String) {
        pendingOrientationClears.remove(token)?.let { window.decorView.removeCallbacks(it) }
        if (orientationOverrides.remove(token) != null) resolveAndApplyOrientation()
    }

    /**
     * Releases an orientation override a moment later instead of immediately, so the 3D shell
     * handing over to a game (and the game handing back) does not flash through portrait/auto
     * in between. Re-setting the same token cancels the pending release.
     */
    fun clearOrientationOverrideDeferred(token: String, delayMs: Long = 800L) {
        if (!orientationOverrides.containsKey(token)) return
        pendingOrientationClears.remove(token)?.let { window.decorView.removeCallbacks(it) }
        val release = Runnable {
            pendingOrientationClears.remove(token)
            if (orientationOverrides.remove(token) != null) {
                // If another screen has taken over requestedOrientation meanwhile, leave it alone;
                // otherwise fall back to the normal lock/override.
                if (requestedOrientation == lastAppliedOrientation) {
                    resolveAndApplyOrientation()
                }
            }
        }
        pendingOrientationClears[token] = release
        window.decorView.postDelayed(release, delayMs)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        val preferences = AppPreferences(this)
        if (preferences.getProUnlockedSync()) {
            setTheme(R.style.Theme_EmuCoreD_Splash_Pro)
        }
        installSplashScreen().setKeepOnScreenCondition { keepSplashVisible }
        applyEdgeToEdge()
        super.onCreate(savedInstanceState)
        restoredFromSavedState = savedInstanceState != null

        GamepadManager.ensureInitialized(this)
        KeyboardMouseManager.ensureInitialized(this)
        KeyboardMouseManager.setPointerCaptureListener { enabled ->
            runOnUiThread { updatePointerCapture(enabled) }
        }
        window.decorView.setOnCapturedPointerListener { _, event ->
            if (event.actionMasked == MotionEvent.ACTION_SCROLL) {
                NativeApp.onHostMouseWheel(
                    event.getAxisValue(MotionEvent.AXIS_HSCROLL),
                    event.getAxisValue(MotionEvent.AXIS_VSCROLL)
                )
            }
            KeyboardMouseManager.handleCapturedPointerEvent(event)
        }
        appliedLanguageTag = preferences.getStoredLanguageTagSync()

        lifecycleScope.launch {
            preferences.languageTag
                .drop(1)
                .distinctUntilChanged()
                .collect { languageTag ->
                    if (languageTag != appliedLanguageTag) {
                        appliedLanguageTag = languageTag
                        recreate()
                    }
                }
        }

        lifecycleScope.launch {
            preferences.interfaceScale.collect { scale ->
                preferences.rememberInterfaceScale(scale)
                InterfaceScale.apply(this@MainActivity, windowConfiguration, scale)
            }
        }

        AppMotion.applyToDialogs(this)
        lifecycleScope.launch {
            preferences.animationSpeeds.collect { speeds ->
                preferences.rememberAnimationSpeeds(speeds)
                AppMotion.apply(speeds)
                AppMotion.applyToDialogs(this@MainActivity)
            }
        }

        UiSoundManager.init(applicationContext)
        lifecycleScope.launch {
            // Unrelated DataStore writes re-emit this flow; only real sound changes may re-request audio focus.
            preferences.uiSoundSettings.distinctUntilChanged().collect { UiSoundManager.applySettings(it) }
        }

        lifecycleScope.launch {
            preferences.orientationLock
                .distinctUntilChanged()
                .collect { lock ->
                    if (!launchedFromTv) {
                        applyOrientationLock(lock)
                    }
                }
        }

        setContent {
            val customFontRepository = remember { CustomFontRepository(applicationContext) }
            val themeMode by preferences.themeMode.collectAsState(initial = ThemeMode.SYSTEM)
            val customTheme by preferences.customTheme.collectAsState(initial = CustomThemeConfig.Default)
            val themePackageRepository = remember { ThemePackageRepository.getInstance(applicationContext) }
            val themePackageId by preferences.themePackageId.collectAsState(initial = null)
            val installedThemePackages by themePackageRepository.installed.collectAsState(
                initial = themePackageRepository.installedSync()
            )
            // A Store "Try on" shows an installed package for a moment without saving it.
            val tryOnPackageId by com.sbro.emucored.ui.store.ThemeTryOn.packageId.collectAsState()
            val tryOnPackage = remember(tryOnPackageId, installedThemePackages) {
                tryOnPackageId?.let { id -> installedThemePackages.firstOrNull { it.id == id } }
            }
            val savedThemePackage = remember(themePackageId, installedThemePackages) {
                installedThemePackages.firstOrNull { it.id == themePackageId }
            }
            val themePackage = tryOnPackage ?: savedThemePackage
            val effectiveThemeMode = if (tryOnPackage != null) ThemeMode.PACKAGE else themeMode
            val fontChoice by preferences.appFontChoice.collectAsState(initial = AppFontChoice.SYSTEM)
            val appFontScale by preferences.appFontScale.collectAsState(initial = 1f)
            val customFontRevision by preferences.customFontRevision.collectAsState(initial = 0)
            val tvInterfaceMode by preferences.tvInterfaceMode.collectAsState(initial = TvInterfaceMode.AUTO)
            val tvUiEnvironment = remember(tvInterfaceMode, launchedFromTv) {
                TvUiPolicy.resolve(
                    context = applicationContext,
                    mode = tvInterfaceMode,
                    launchedFromTv = launchedFromTv
                )
            }
            var isEmulationActive by remember { mutableStateOf(false) }
            val systemDarkTheme = isSystemInDarkTheme()
            val darkTheme = effectiveThemeMode.isDark(systemDarkTheme, customTheme, themePackage)

            SideEffect {
                appliedDarkTheme = darkTheme
                applySystemBarTheme(darkTheme)
                tvUiEnabled = tvUiEnvironment.enabled
            }

            CompositionLocalProvider(
                LocalTvUiEnvironment provides tvUiEnvironment,
                com.sbro.emucored.ui.common.LocalGameCoverAspectRatio provides
                    3f / 4f
            ) {
                EmuCoreDTheme(
                    themeMode = effectiveThemeMode,
                    customTheme = customTheme,
                    themePackage = themePackage,
                    fontChoice = fontChoice,
                    fontScale = appFontScale,
                    customFontFile = customFontRepository.installedFile(),
                    customFontRevision = customFontRevision,
                    enableCrtOverlay = !isEmulationActive
                ) {
                    com.sbro.emucored.navigation.UniformInAppBack(this@MainActivity) {
                        com.sbro.emucored.tv.TvSupport {
                        AppNavigation(
                            launchIntentVersion = launchIntentVersion,
                            restoredFromSavedState = restoredFromSavedState,
                            onStartupReady = {
                                keepSplashVisible = false
                            },
                            onEmulationActiveChanged = {
                                isEmulationActive = it
                                UiSoundManager.setEmulationActive(it)
                            },
                            onEmulationSessionCompleted = { activePlayTimeMs ->
                                recordCompletedEmulationSession(preferences, activePlayTimeMs)
                            }
                        )
                        }
                    }
                }
            }
        }
    }

    private fun recordCompletedEmulationSession(
        preferences: AppPreferences,
        activePlayTimeMs: Long
    ) {
        val app = application as EmuCoreDApp
        app.applicationScope.launch {
            preferences.recordInAppReviewSession(activePlayTimeMs)
            withContext(Dispatchers.Main.immediate) {
                if (lifecycle.currentState == Lifecycle.State.DESTROYED) return@withContext
                lifecycleScope.launch {
                    delay(IN_APP_REVIEW_HOME_SETTLE_DELAY_MS.milliseconds)
                    awaitResumedAndAttemptInAppReview(preferences)
                }
            }
        }
    }

    private suspend fun awaitResumedAndAttemptInAppReview(preferences: AppPreferences) {
        val state = lifecycle.currentStateFlow.first { currentState ->
            currentState == Lifecycle.State.DESTROYED ||
                currentState.isAtLeast(Lifecycle.State.RESUMED)
        }
        if (state == Lifecycle.State.DESTROYED) return
        attemptInAppReview(preferences)
    }

    private suspend fun attemptInAppReview(preferences: AppPreferences) {
        if (reviewRequestInFlight) return
        if (!lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)) return
        if (!PlayInAppReviewManager.canRequest(this)) return

        reviewRequestInFlight = true
        val claimedAtMs = preferences.claimInAppReviewAttempt()
        if (claimedAtMs == null) {
            reviewRequestInFlight = false
            return
        }
        if (!lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)) {
            reviewRequestInFlight = false
            releaseReviewAttemptAndRetryWhenResumed(preferences, claimedAtMs)
            return
        }

        PlayInAppReviewManager.request(this) { result ->
            reviewRequestInFlight = false
            when (result) {
                PlayInAppReviewManager.Result.COMPLETED -> {
                    (application as EmuCoreDApp).applicationScope.launch {
                        preferences.markInAppReviewRequested(claimedAtMs)
                    }
                }
                PlayInAppReviewManager.Result.ACTIVITY_NOT_READY -> {
                    releaseReviewAttemptAndRetryWhenResumed(preferences, claimedAtMs)
                }
                PlayInAppReviewManager.Result.RETRYABLE_FAILURE -> {
                    Log.w(TAG, "In-app review failed; retry remains available after cooldown")
                }
            }
        }
    }

    private fun releaseReviewAttemptAndRetryWhenResumed(
        preferences: AppPreferences,
        claimedAtMs: Long
    ) {
        val app = application as EmuCoreDApp
        app.applicationScope.launch {
            preferences.releaseInAppReviewAttempt(claimedAtMs)
            withContext(Dispatchers.Main.immediate) {
                scheduleReviewRetryAfterResume(preferences)
            }
        }
    }

    private fun scheduleReviewRetryAfterResume(preferences: AppPreferences) {
        if (reviewRetryAfterResumeScheduled || lifecycle.currentState == Lifecycle.State.DESTROYED) return
        reviewRetryAfterResumeScheduled = true
        lifecycleScope.launch {
            try {
                val state = lifecycle.currentStateFlow.first { currentState ->
                    currentState == Lifecycle.State.DESTROYED ||
                        currentState.isAtLeast(Lifecycle.State.RESUMED)
                }
                if (state == Lifecycle.State.DESTROYED) return@launch
                delay(IN_APP_REVIEW_HOME_SETTLE_DELAY_MS.milliseconds)
                attemptInAppReview(preferences)
            } finally {
                reviewRetryAfterResumeScheduled = false
            }
        }
    }

    private fun applySystemBarTheme(darkTheme: Boolean) {
        applyEdgeToEdge()

        val controller = WindowCompat.getInsetsController(window, window.decorView)
        val useDarkIcons = !darkTheme
        controller.isAppearanceLightStatusBars = useDarkIcons
        controller.isAppearanceLightNavigationBars = useDarkIcons
        controller.systemBarsBehavior =
            WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        controller.hide(WindowInsetsCompat.Type.statusBars())
    }

    override fun onStart() {
        super.onStart()
        UiSoundManager.setAppForeground(true)
    }

    override fun onStop() {
        // Keep music running across rotation/recreate (activity is momentarily stopped).
        if (!isChangingConfigurations) UiSoundManager.setAppForeground(false)
        super.onStop()
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        windowConfiguration = Configuration(newConfig)
        InterfaceScale.apply(this, windowConfiguration, InterfaceScale.current)
    }

    override fun onResume() {
        super.onResume()
        UiSoundManager.refresh()
        KeyboardMouseManager.refreshConnectionState()
        window.decorView.post {
            applySystemBarTheme(appliedDarkTheme)
        }
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) {
            applySystemBarTheme(appliedDarkTheme)
            KeyboardMouseManager.refreshConnectionState()
            KeyboardMouseManager.refreshPointerCapture()
        } else {
            KeyboardMouseManager.releaseAll()
            updatePointerCapture(false)
        }
    }

    override fun onPause() {
        KeyboardMouseManager.releaseAll()
        updatePointerCapture(false)
        super.onPause()
    }

    override fun onDestroy() {
        KeyboardMouseManager.setPointerCaptureListener(null)
        KeyboardMouseManager.releaseAll()
        super.onDestroy()
    }

    private fun updatePointerCapture(enabled: Boolean) {
        val decorView = window.decorView
        if (enabled && hasWindowFocus()) {
            // Android would light up the whole window while it has the focus, and the game picture with it.
            decorView.defaultFocusHighlightEnabled = false
            decorView.isFocusable = true
            decorView.isFocusableInTouchMode = true
            if (!decorView.hasFocus()) decorView.requestFocus()
            if (!decorView.hasPointerCapture()) {
                decorView.post {
                    if (!isFinishing && hasWindowFocus() && !decorView.hasPointerCapture()) {
                        decorView.requestPointerCapture()
                    }
                }
            }
        } else {
            if (decorView.hasPointerCapture()) {
                decorView.releasePointerCapture()
            }
            decorView.isFocusable = false
            decorView.isFocusableInTouchMode = false
            // A remote has to find the focus where it was when a dialog or another app closes.
            if (!tvUiEnabled || decorView.isFocused) decorView.clearFocus()
        }
    }

    private fun applyEdgeToEdge() {
        enableEdgeToEdge(
            statusBarStyle = SystemBarStyle.auto(
                Color.TRANSPARENT,
                Color.TRANSPARENT
            ),
            navigationBarStyle = SystemBarStyle.auto(
                Color.TRANSPARENT,
                Color.TRANSPARENT
            )
        )
        // enableEdgeToEdge enables contrast for SystemBarStyle.auto on API 29+.
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            window.isNavigationBarContrastEnforced = false
        }
    }

    override fun onNewIntent(intent: android.content.Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        launchIntentVersion++
    }

    @SuppressLint("RestrictedApi", "GestureBackNavigation")
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (KeyboardMouseManager.handleKeyBindingCapture(event)) return true

        val fromController = GamepadManager.isGameControllerEvent(event)
        // The app's own screens know buttons by what is printed on them; the game mapping keeps the raw codes.
        val uiEvent = if (fromController) event.withStandardKeyCode() else event
        if (!fromController &&
            GamepadManager.isBindableInputDevice(event.device, GamepadManager.physicalKeyCode(event))
        ) {
            // Secondary controller nodes (paddles, M1/M2, Share on a keyboard-class device).
            if (GamepadManager.handleBindingCapture(event)) return true
            if (GamepadManager.isEmulationInputEnabled() && GamepadManager.handleKeyEvent(event)) return true
        }
        if (fromController) {
            if (GamepadManager.handleBindingCapture(event)) return true
            if (GamepadManager.isEmulationInputEnabled()) {
                if (GamepadUiInputRouter.handleEmulationOverlayKeyEvent(uiEvent)) return true
                if (GamepadManager.handleKeyEvent(event)) return true
            } else {
                if (NintendoShellHost.handleKeyEvent(uiEvent)) return true
                if (GamepadUiInputRouter.handleKeyEvent(uiEvent)) return true
                if (GamepadUiInputRouter.shouldMapToPrimaryClick(uiEvent)) {
                    return super.dispatchKeyEvent(event.withKeyCode(KeyEvent.KEYCODE_DPAD_CENTER))
                }
            }
        }

        if (!GamepadManager.isEmulationInputEnabled() && NintendoShellHost.handleKeyEvent(uiEvent)) {
            return true
        }

        if (GamepadManager.isEmulationInputEnabled() && KeyboardMouseManager.handleKeyEvent(event)) {
            return true
        }

        if (GamepadManager.isEmulationInputEnabled() && shouldRouteHostKeyEvent(event)) {
            when (event.action) {
                // Through the bridge, so the DS core and the button remapper get it too.
                KeyEvent.ACTION_DOWN -> EmulatorBridge.setPadButton(0, event.keyCode, 0, true)
                KeyEvent.ACTION_UP -> EmulatorBridge.setPadButton(0, event.keyCode, 0, false)
            }
            return true
        }

        return super.dispatchKeyEvent(event)
    }

    override fun onGenericMotionEvent(event: MotionEvent?): Boolean {
        if (event != null && !GamepadManager.isEmulationInputEnabled()) {
            if (NintendoShellHost.handleMotionEvent(event)) return true
        }
        if (event != null && !GamepadManager.isEmulationInputEnabled() && GamepadManager.isGameControllerEvent(event)) {
            if (GamepadUiInputRouter.handleMotionEvent(event)) return true
        }
        if (event != null && GamepadManager.handleMotionEvent(event)) return true
        return super.onGenericMotionEvent(event)
    }

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean {
        if (KeyboardMouseManager.handleMouseBindingCapture(event)) return true
        if (GamepadManager.handleMotionBindingCapture(event)) return true
        if (GamepadManager.isEmulationInputEnabled() && handleMouseMotionEvent(event)) return true
        return super.dispatchGenericMotionEvent(event)
    }

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        if (KeyboardMouseManager.handleMouseBindingCapture(event)) return true
        if (GamepadManager.isEmulationInputEnabled() && handleMouseTouchEvent(event)) return true
        return super.dispatchTouchEvent(event)
    }

    @SuppressLint("GestureBackNavigation")
    private fun shouldRouteHostKeyEvent(event: KeyEvent): Boolean {
        // Physical keyboards are owned by KeyboardMouseManager, including explicit
        // unbinds. The legacy path remains for D-pad-only remotes that cannot use
        // the keyboard mapping layer.
        val device = event.device ?: return false
        if (device.supportsSource(android.view.InputDevice.SOURCE_KEYBOARD)) return false
        return isHostPadKeyCode(event.keyCode)
    }

    private fun isHostPadKeyCode(keyCode: Int): Boolean {
        return when (keyCode) {
            KeyEvent.KEYCODE_DPAD_UP,
            KeyEvent.KEYCODE_DPAD_RIGHT,
            KeyEvent.KEYCODE_DPAD_DOWN,
            KeyEvent.KEYCODE_DPAD_LEFT,
            KeyEvent.KEYCODE_BUTTON_Y,
            KeyEvent.KEYCODE_BUTTON_B,
            KeyEvent.KEYCODE_BUTTON_A,
            KeyEvent.KEYCODE_BUTTON_X,
            KeyEvent.KEYCODE_BUTTON_SELECT,
            KeyEvent.KEYCODE_BUTTON_START,
            KeyEvent.KEYCODE_BUTTON_L1,
            KeyEvent.KEYCODE_BUTTON_L2,
            KeyEvent.KEYCODE_BUTTON_R1,
            KeyEvent.KEYCODE_BUTTON_R2,
            KeyEvent.KEYCODE_BUTTON_THUMBL,
            KeyEvent.KEYCODE_BUTTON_THUMBR -> true
            else -> false
        }
    }

    private fun handleMouseTouchEvent(event: MotionEvent): Boolean {
        if (!isMouseEvent(event)) return false

        NativeApp.onHostMousePosition(event.x, event.y)
        val keyboardMouseHandled = KeyboardMouseManager.handleMouseButtonEvent(event) ||
            KeyboardMouseManager.handleMouseMotionEvent(event)

        return when (event.actionMasked) {
            MotionEvent.ACTION_DOWN,
            MotionEvent.ACTION_BUTTON_PRESS -> {
                dispatchPressedMouseButtons(event.buttonState, true)
                true
            }
            MotionEvent.ACTION_UP,
            MotionEvent.ACTION_BUTTON_RELEASE,
            MotionEvent.ACTION_CANCEL -> {
                dispatchPressedMouseButtons(event.buttonState, false)
                true
            }
            MotionEvent.ACTION_MOVE,
            MotionEvent.ACTION_HOVER_MOVE -> true
            else -> keyboardMouseHandled
        }
    }

    private fun handleMouseMotionEvent(event: MotionEvent): Boolean {
        if (!isMouseEvent(event)) return false

        NativeApp.onHostMousePosition(event.x, event.y)
        val keyboardMouseHandled = KeyboardMouseManager.handleMouseButtonEvent(event) ||
            KeyboardMouseManager.handleMouseWheelEvent(event) ||
            KeyboardMouseManager.handleMouseMotionEvent(event)

        if (event.actionMasked == MotionEvent.ACTION_SCROLL) {
            NativeApp.onHostMouseWheel(
                event.getAxisValue(MotionEvent.AXIS_HSCROLL),
                event.getAxisValue(MotionEvent.AXIS_VSCROLL)
            )
            return true
        }

        if (event.actionMasked == MotionEvent.ACTION_BUTTON_PRESS || event.actionMasked == MotionEvent.ACTION_BUTTON_RELEASE) {
            dispatchPressedMouseButtons(event.buttonState, event.actionMasked == MotionEvent.ACTION_BUTTON_PRESS)
            return true
        }

        return keyboardMouseHandled ||
            event.actionMasked == MotionEvent.ACTION_HOVER_MOVE ||
            event.actionMasked == MotionEvent.ACTION_MOVE
    }

    private fun dispatchPressedMouseButtons(buttonState: Int, pressed: Boolean) {
        if ((buttonState and MotionEvent.BUTTON_PRIMARY) != 0) {
            NativeApp.onHostMouseButton(MotionEvent.BUTTON_PRIMARY, pressed)
        }
        if ((buttonState and MotionEvent.BUTTON_SECONDARY) != 0) {
            NativeApp.onHostMouseButton(MotionEvent.BUTTON_SECONDARY, pressed)
        }
        if ((buttonState and MotionEvent.BUTTON_TERTIARY) != 0) {
            NativeApp.onHostMouseButton(MotionEvent.BUTTON_TERTIARY, pressed)
        }
    }

    private fun isMouseEvent(event: MotionEvent): Boolean {
        val source = event.source
        return (source and android.view.InputDevice.SOURCE_MOUSE) ==
            android.view.InputDevice.SOURCE_MOUSE ||
            (source and android.view.InputDevice.SOURCE_MOUSE_RELATIVE) ==
            android.view.InputDevice.SOURCE_MOUSE_RELATIVE
    }

    private fun KeyEvent.withStandardKeyCode(): KeyEvent =
        GamepadManager.standardKeyCode(this).let { if (it == keyCode) this else withKeyCode(it) }

    private fun KeyEvent.withKeyCode(keyCode: Int): KeyEvent {
        return KeyEvent(
            downTime,
            eventTime,
            action,
            keyCode,
            repeatCount,
            metaState,
            deviceId,
            scanCode,
            flags,
            source
        )
    }
}
