package com.sbro.emucored.ui.settings

import com.sbro.emucored.ui.common.safeLaunch
import com.sbro.emucored.ui.common.showNoDocumentPickerMessage
import com.sbro.emucored.ui.common.FadingLazyRow
import android.graphics.Color
import android.os.Build
import android.view.Gravity
import android.view.View
import android.view.WindowManager
import android.net.Uri
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.Keyboard
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material.icons.rounded.Mouse
import androidx.compose.material.icons.rounded.Restore
import androidx.compose.material.icons.rounded.Save
import com.sbro.emucored.core.AudioDefaults
import com.sbro.emucored.core.EmulatorBridge
import com.sbro.emucored.core.GpuHardwareProfiles
import com.sbro.emucored.core.KeyboardMouseBindings
import com.sbro.emucored.core.KeyboardMouseManager
import com.sbro.emucored.data.resolveAgainst
import com.sbro.emucored.data.forPlatform
import com.sbro.emucored.core.PlatformUiCapabilities
import com.sbro.emucored.core.buildUpscaleOptions
import com.sbro.emucored.core.upscaleKeyToMultiplier
import com.sbro.emucored.core.upscaleMultiplierKey
import com.sbro.emucored.core.AzaharCoreOptions
import com.sbro.emucored.core.azaharCoreOptionHelpRes
import com.sbro.emucored.core.AzaharCoreOptionLocalization
import com.sbro.emucored.core.CoreOptionStore
import androidx.compose.material.icons.rounded.Tune
import com.sbro.emucored.ui.common.AppAlertDialog as AlertDialog
import com.sbro.emucored.ui.theme.style.Button
import androidx.compose.material3.ButtonDefaults
import com.sbro.emucored.ui.theme.style.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import com.sbro.emucored.ui.theme.style.FilterChip
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import com.sbro.emucored.ui.common.SyncedSlider
import com.sbro.emucored.ui.theme.style.Surface
import com.sbro.emucored.ui.theme.style.Switch
import androidx.compose.material3.Text
import com.sbro.emucored.ui.theme.style.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.RectangleShape
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.layout.layout
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.compose.ui.window.DialogWindowProvider
import androidx.core.graphics.drawable.toDrawable
import com.sbro.emucored.R
import com.sbro.emucored.data.AppPreferences
import com.sbro.emucored.data.DisplayCrop
import com.sbro.emucored.data.GameLibraryCacheRepository
import com.sbro.emucored.data.textures.TexturePackIdentity
import com.sbro.emucored.data.GameItem
import com.sbro.emucored.data.GameRepository
import com.sbro.emucored.data.KeyboardMouseSettings
import com.sbro.emucored.data.PerGameInterfaceSettings
import com.sbro.emucored.data.PerGameSettings
import com.sbro.emucored.data.PerGameSettingsRepository
import com.sbro.emucored.data.PerformanceOverlayMetrics
import com.sbro.emucored.data.RetroArchShaderPreset
import com.sbro.emucored.data.RetroArchShaderRepository
import com.sbro.emucored.data.SettingsSnapshot
import com.sbro.emucored.data.TouchControlPressEffect
import com.sbro.emucored.data.TouchControlVisualStyle
import com.sbro.emucored.ui.common.GameCoverArt
import com.sbro.emucored.ui.emulation.globalInterfaceSettings
import com.sbro.emucored.ui.emulation.readInterfaceSettings
import com.sbro.emucored.ui.common.ManagerGameSelector
import com.sbro.emucored.ui.common.gameCoverAspectRatio
import com.sbro.emucored.ui.common.gameCoverContentScale
import com.sbro.emucored.ui.common.isGenerated3dCover
import com.sbro.emucored.ui.common.ScreenTopBar
import com.sbro.emucored.ui.common.StickyTabHeader
import com.sbro.emucored.ui.common.appScreenTopPadding
import com.sbro.emucored.ui.common.rememberStickyTabHeaderPinned
import com.sbro.emucored.ui.common.stickyTabTopInset
import com.sbro.emucored.ui.common.SettingHelpButton
import com.sbro.emucored.ui.common.gamepadFocusableCard
import com.sbro.emucored.ui.common.premiumFilterChipColors
import com.sbro.emucored.ui.common.tvGamepadFocusableCard
import com.sbro.emucored.ui.common.tvFocusGroup
import com.sbro.emucored.ui.common.navigationBarsHorizontalPaddingValues
import com.sbro.emucored.core.platform.CoreOptionPreferences
import com.sbro.emucored.core.platform.CoreOptionSchema
import com.sbro.emucored.core.platform.CoreOptionDefinition
import com.sbro.emucored.core.platform.ConsolePlatform
import com.sbro.emucored.core.platform.SettingsCategory
import com.sbro.emucored.ui.theme.ScreenHorizontalPadding
import com.sbro.emucored.ui.theme.neon.LocalNeonTheme
import com.sbro.emucored.ui.theme.neon.NeonSystemBanner
import org.json.JSONObject
import java.text.DateFormat
import kotlin.math.roundToInt
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import com.sbro.emucored.ui.theme.neon.neonChipShape
import com.sbro.emucored.ui.theme.neon.neonShape

private enum class GameSettingsManagerTab {
    Core,
    Runtime,
    Audio,
    Controls,
}

// The Azahar core has no network options, so the game manager offers no
// Network tab.
private val SupportedGameSettingsManagerTabs = listOf(
    GameSettingsManagerTab.Core,
    GameSettingsManagerTab.Runtime,
    GameSettingsManagerTab.Audio,
    GameSettingsManagerTab.Controls
)

private val GameSettingsSectionContentPadding = 16.dp
private const val SHADER_PRESET_USE_GLOBAL = "__emucored_use_global_shader__"

@Composable
fun PerGameSettingsManagerScreen(
    initialGamePath: String? = null,
    onOpenControlsLayoutEditor: (GameItem) -> Unit,
    onBackClick: () -> Unit,
    onOpenTextureManager: ((GameItem) -> Unit)? = null,
    onOpenGpuDriver: ((GameItem) -> Unit)? = null
) {
    val context = LocalContext.current
    val customDriversSupported = remember { com.sbro.emucored.core.GpuDriverSupport.deviceSupported() }
    val repository = remember(context) { PerGameSettingsRepository(context) }
    val coreOptionPreferences = remember(context) { CoreOptionPreferences(context) }
    val gpuDriverPreferences = remember(context) { com.sbro.emucored.core.GpuDriverPreferences(context) }
    fun resetCoreOverrides(gameKey: String) {
        ConsolePlatform.entries.forEach {
            coreOptionPreferences.resetGame(it, gameKey)
            gpuDriverPreferences.clearGame(it, gameKey)
        }
    }
    fun syncCoreOverrides(profile: PerGameSettings) {
        val platform = PlatformUiCapabilities.forGame(profile.gameKey, profile.gamePlatform).platform.console
        if (platform !in setOf(ConsolePlatform.N3DS, ConsolePlatform.NDS))
            coreOptionPreferences.replaceGameOverrides(platform, profile.gameKey, profile.coreOptions)
    }
    val shaderRepository = remember(context) { RetroArchShaderRepository(context) }
    val preferences = remember(context) { AppPreferences(context) }
    val libraryCacheRepository = remember(context) { GameLibraryCacheRepository(context) }
    val settingsSnapshot by preferences.settingsSnapshot.collectAsState(initial = SettingsSnapshot())
    val interfaceDefaults by preferences.globalInterfaceSettings.collectAsState(initial = PerGameInterfaceSettings())
    val rootPaths by preferences.gamePaths.collectAsState(initial = emptyList())
    val preferEnglishTitles by preferences.preferEnglishGameTitles.collectAsState(initial = false)
    val scope = rememberCoroutineScope()
    val lifecycleOwner = LocalLifecycleOwner.current
    val profileMutationMutex = remember { Mutex() }
    var profiles by remember { mutableStateOf(emptyList<PerGameSettings>()) }
    var shaderPresets by remember { mutableStateOf(emptyList<RetroArchShaderPreset>()) }
    var libraryGames by remember { mutableStateOf(emptyList<GameItem>()) }
    var selectedGamePath by rememberSaveable { mutableStateOf(initialGamePath) }
    var selectedTab by rememberSaveable { mutableStateOf(GameSettingsManagerTab.Core) }
    var isOpeningGameTool by remember { mutableStateOf(false) }
    var showTopBarMenu by remember { mutableStateOf(false) }
    val pendingDeleteProfile = remember { mutableStateOf<PerGameSettings?>(null) }
    val showResetAllDialog = remember { mutableStateOf(false) }
    val topInset = appScreenTopPadding()
    val bottomInset = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding()
    val horizontalSystemBarPadding = navigationBarsHorizontalPaddingValues()
    val listState = rememberLazyListState()
    val stickyTabInset = stickyTabTopInset()
    val tabsPinned = rememberStickyTabHeaderPinned(listState, "game-settings-tabs")
    val exportSuccess = stringResource(R.string.game_settings_manager_export_success)
    val exportFailure = stringResource(R.string.game_settings_manager_export_failure)
    val importSuccess = stringResource(R.string.game_settings_manager_import_success)
    val importFailure = stringResource(R.string.game_settings_manager_import_failure)
    val controlsLayoutSaveFailure = stringResource(R.string.controls_editor_save_failed)
    val profileBadge = stringResource(R.string.game_settings_manager_profile_active_short)

    fun refreshProfiles() {
        scope.launch {
            profiles = profileMutationMutex.withLock {
                withContext(Dispatchers.IO) { repository.getAll() }
            }
        }
    }

    suspend fun persistDraft(draft: PerGameSettings): List<PerGameSettings> {
        return profileMutationMutex.withLock {
            withContext(Dispatchers.IO) {
                val currentProfile = repository.get(draft.gameKey)
                // Interface options stay sparse: only values that differ from the app settings
                // belong to the game, so the rest keeps following later global changes.
                val interfaceOverrides = draft.interfaceSettings
                    ?.overridesComparedWith(preferences.readInterfaceSettings())
                repository.save(
                    draft.copy(
                        touchControlsLayout = currentProfile?.touchControlsLayout,
                        customTouchControls = currentProfile?.customTouchControls,
                        interfaceSettings = interfaceOverrides,
                        providedKeys = null
                    )
                )
                syncCoreOverrides(draft)
                repository.getAll()
            }
        }
    }

    fun toast(message: String) {
        Toast.makeText(context, message, Toast.LENGTH_SHORT).show()
    }

    LaunchedEffect(repository) {
        profiles = withContext(Dispatchers.IO) {
            repository.getAll()
        }
    }

    LaunchedEffect(shaderRepository) {
        shaderPresets = withContext(Dispatchers.IO) {
            shaderRepository.listPresets()
        }
    }

    DisposableEffect(lifecycleOwner, repository) {
        val observer = LifecycleEventObserver { _, event ->
            if (event == Lifecycle.Event.ON_RESUME) {
                isOpeningGameTool = false
                refreshProfiles()
            }
        }
        lifecycleOwner.lifecycle.addObserver(observer)
        onDispose { lifecycleOwner.lifecycle.removeObserver(observer) }
    }

    LaunchedEffect(rootPaths, preferEnglishTitles) {
        libraryGames = withContext(Dispatchers.IO) {
            rootPaths.takeIf { it.isNotEmpty() }
                ?.let { libraryCacheRepository.loadSnapshot(GameLibraryCacheRepository.libraryKey(it), preferEnglishTitles).games }
                .orEmpty()
        }
    }

    val exportLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.CreateDocument("application/json")
    ) { uri: Uri? ->
        if (uri == null) return@rememberLauncherForActivityResult
        scope.launch {
            val success = withContext(Dispatchers.IO) {
                runCatching {
                    context.contentResolver.openOutputStream(uri)?.use { output ->
                        output.write(repository.exportJson().toString(2).toByteArray())
                    } != null
                }.getOrDefault(false)
            }
            toast(if (success) exportSuccess else exportFailure)
        }
    }

    val importLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri: Uri? ->
        if (uri == null) return@rememberLauncherForActivityResult
        scope.launch {
            val success = withContext(Dispatchers.IO) {
                runCatching {
                    val json = context.contentResolver.openInputStream(uri)?.use { input ->
                        JSONObject(input.readBytes().decodeToString())
                    } ?: return@runCatching false
                    val previousKeys = repository.getAll().map { it.gameKey }
                    repository.importJson(json)
                    previousKeys.forEach(::resetCoreOverrides)
                    // An imported profile replaces its complete override set.
                    repository.getAll().forEach(::syncCoreOverrides)
                    true
                }.getOrDefault(false)
            }
            if (success) refreshProfiles()
            toast(if (success) importSuccess else importFailure)
        }
    }

    val availableGames = remember(libraryGames, profiles) {
        val libraryByPath = libraryGames.associateBy { it.path }
        val profileOnlyGames = profiles
            .filterNot { it.gameKey in libraryByPath }
            .map { profile ->
                GameItem(
                    path = profile.gameKey,
                    title = profile.gameTitle,
                    fileName = profile.gameTitle,
                    fileSize = 0L,
                    lastModified = profile.updatedAt,
                    serial = profile.gameSerial,
                    platform = PlatformUiCapabilities.forGame(profile.gameKey, profile.gamePlatform).platform
                )
            }
        (libraryGames + profileOnlyGames).sortedBy { it.title.lowercase() }
    }
    val profileGameKeys = remember(profiles) {
        profiles.mapTo(HashSet()) { it.gameKey }
    }
    val selectedGame = remember(availableGames, selectedGamePath) {
        selectedGamePath?.let { path -> availableGames.firstOrNull { it.path == path } }
    }
    LaunchedEffect(selectedGame) {
        if (!PlatformUiCapabilities.forGame(selectedGame?.path, selectedGame?.platform).supportsAudioOptions && selectedTab == GameSettingsManagerTab.Audio) {
            selectedTab = GameSettingsManagerTab.Core
        }
    }
    val selectedProfile = remember(profiles, selectedGamePath) {
        selectedGamePath?.let { path -> profiles.firstOrNull { it.gameKey == path } }
    }

    LaunchedEffect(initialGamePath, availableGames, profiles) {
        val requestedGame = initialGamePath?.let { path -> availableGames.firstOrNull { it.path == path } }
        when {
            requestedGame != null && selectedGamePath != requestedGame.path -> {
                selectedGamePath = requestedGame.path
            }
            selectedGamePath == null || availableGames.none { it.path == selectedGamePath } -> {
                selectedGamePath = profiles.firstOrNull()?.gameKey ?: availableGames.firstOrNull()?.path
            }
        }
    }

    val neonThemeActive = LocalNeonTheme.current
    LaunchedEffect(selectedTab) {
        listState.scrollToItem(0)
    }
    LazyColumn(
        state = listState,
        modifier = Modifier
            .fillMaxSize()
            .background(MaterialTheme.colorScheme.background)
            .padding(horizontalSystemBarPadding)
            .padding(top = stickyTabInset),
        contentPadding = PaddingValues(
            start = ScreenHorizontalPadding,
            end = ScreenHorizontalPadding,
            bottom = 24.dp + bottomInset
        ),
        verticalArrangement = Arrangement.spacedBy(16.dp)
    ) {
        item {
            ScreenTopBar(
                title = stringResource(R.string.game_settings_manager_title),
                onBackClick = onBackClick,
                modifier = Modifier.padding(
                    top = (topInset - stickyTabInset).coerceAtLeast(0.dp)
                ),
                actions = {
                    Box {
                        IconButton(onClick = { showTopBarMenu = true }) {
                            Icon(
                                imageVector = Icons.Rounded.MoreVert,
                                contentDescription = stringResource(R.string.settings_more_options),
                                tint = MaterialTheme.colorScheme.onSurface
                            )
                        }
                        DropdownMenu(
                            expanded = showTopBarMenu,
                            onDismissRequest = { showTopBarMenu = false }
                        ) {
                            DropdownMenuItem(
                                text = { Text(stringResource(R.string.game_settings_manager_export_title)) },
                                leadingIcon = {
                                    Icon(
                                        imageVector = Icons.Rounded.Save,
                                        contentDescription = null
                                    )
                                },
                                onClick = {
                                    showTopBarMenu = false
                                    exportLauncher.safeLaunch("emucored-game-settings.json") { context.showNoDocumentPickerMessage() }
                                }
                            )
                            DropdownMenuItem(
                                text = { Text(stringResource(R.string.game_settings_manager_import_title)) },
                                leadingIcon = {
                                    Icon(
                                        imageVector = Icons.Rounded.FolderOpen,
                                        contentDescription = null
                                    )
                                },
                                onClick = {
                                    showTopBarMenu = false
                                    importLauncher.safeLaunch(arrayOf("application/json", "*/*")) { context.showNoDocumentPickerMessage() }
                                }
                            )
                            selectedProfile?.let { profile ->
                                DropdownMenuItem(
                                    text = { Text(stringResource(R.string.delete)) },
                                    leadingIcon = {
                                        Icon(
                                            imageVector = Icons.Rounded.DeleteOutline,
                                            contentDescription = null,
                                            tint = MaterialTheme.colorScheme.error
                                        )
                                    },
                                    onClick = {
                                        showTopBarMenu = false
                                        pendingDeleteProfile.value = profile
                                    }
                                )
                            }
                            DropdownMenuItem(
                                text = { Text(stringResource(R.string.game_settings_manager_reset_all_title)) },
                                leadingIcon = {
                                    Icon(
                                        imageVector = Icons.Rounded.Restore,
                                        contentDescription = null,
                                        tint = MaterialTheme.colorScheme.error
                                    )
                                },
                                onClick = {
                                    showTopBarMenu = false
                                    showResetAllDialog.value = true
                                }
                            )
                        }
                    }
                }
            )
        }

        if (neonThemeActive) {
            item {
                NeonSystemBanner()
            }
        }

        item {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Column(
                    modifier = Modifier.weight(1f),
                    verticalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    Text(
                        text = stringResource(R.string.game_settings_manager_choose_game),
                        style = MaterialTheme.typography.headlineSmall.copy(fontWeight = FontWeight.Bold),
                        color = MaterialTheme.colorScheme.onBackground
                    )
                    Text(
                        text = selectedGame?.let { game ->
                            listOfNotNull(game.title, game.serial?.takeIf { it.isNotBlank() }).joinToString("  /  ")
                        } ?: stringResource(R.string.game_settings_manager_no_games),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
                selectedGame?.let { game ->
                    IconButton(
                        onClick = {
                            scope.launch {
                                profiles = withContext(Dispatchers.IO) {
                                    repository.delete(game.path)
                                    resetCoreOverrides(game.path)
                                    repository.getAll()
                                }
                            }
                        }
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Restore,
                            contentDescription = stringResource(R.string.game_settings_manager_reset_game_title),
                            tint = MaterialTheme.colorScheme.primary,
                            modifier = Modifier.size(30.dp)
                        )
                    }
                }
            }
        }

        if (availableGames.isNotEmpty()) {
            item {
                ManagerGameSelector(
                    games = availableGames,
                    selectedPath = selectedGamePath,
                    onSelected = { game -> selectedGamePath = game.path },
                    horizontalContentPadding = ScreenHorizontalPadding,
                    fullBleedPadding = ScreenHorizontalPadding,
                    extraBadge = { game -> if (game.path in profileGameKeys) profileBadge else null }
                )
            }

            stickyHeader(key = "game-settings-tabs") {
                StickyTabHeader(
                    showDivider = tabsPinned,
                    modifier = Modifier.gameManagerFullBleed()
                ) {
                    GameSettingsManagerTabRow(
                        supportsAudio = PlatformUiCapabilities.forGame(selectedGame?.path, selectedGame?.platform).supportsAudioOptions,
                        selectedTab = selectedTab,
                        onSelected = { selectedTab = it }
                    )
                }
            }

            selectedGame?.let { game ->
                item {
                    val storedProfile = profiles.firstOrNull { it.gameKey == game.path }
                    val defaultProfile = remember(settingsSnapshot, interfaceDefaults, game) {
                        settingsSnapshot.forPlatform(
                            PlatformUiCapabilities.forGame(game.path, game.platform).platform
                        ).toPerGameSettings(game).copy(interfaceSettings = interfaceDefaults)
                    }
                    val editableProfile = remember(storedProfile, defaultProfile) {
                        (storedProfile ?: defaultProfile).resolveAgainst(defaultProfile)
                    }
                    var draft by remember(game.path, editableProfile) { mutableStateOf(editableProfile) }
                    var hasUserChange by remember(game.path, editableProfile) { mutableStateOf(false) }
                    val capabilities = PlatformUiCapabilities.forGame(game.path, game.platform)
                    val maxUpscaleMultiplier = remember(game.path, game.platform, draft.renderer) {
                        capabilities.maxUpscaleMultiplier(
                            EmulatorBridge.getMaxUpscaleMultiplier(capabilities.normalizeRenderer(draft.renderer))
                        )
                    }

                    LaunchedEffect(draft) {
                        if (hasUserChange) {
                            profiles = persistDraft(draft)
                        } else {
                            hasUserChange = true
                        }
                    }

                    GameSettingsManagerEditorPanel(
                        game = game,
                        draft = draft,
                        defaultProfile = defaultProfile,
                        selectedTab = selectedTab,
                        maxUpscaleMultiplier = maxUpscaleMultiplier,
                        shaderPresets = shaderPresets,
                        onRemoveShaderPresets = { paths ->
                            var removalCommitted = false
                            val removed = com.sbro.emucored.data.RemovedShaderPresetPaths(paths)
                            try {
                                profileMutationMutex.withLock {
                                    withContext(Dispatchers.IO) {
                                        shaderRepository.removePresets(paths).getOrThrow()
                                        removalCommitted = true
                                        com.sbro.emucored.data.ShaderPresetSelectionCleanup.clearRemovedSelections(
                                            preferences, repository, paths
                                        )
                                    }
                                }
                                true
                            } catch (error: kotlinx.coroutines.CancellationException) { throw error }
                            catch (_: Exception) { false }
                            finally {
                                if (removalCommitted) withContext(kotlinx.coroutines.NonCancellable) {
                                    if (removed.contains(draft.shaderChainPreset)) draft = draft.copy(
                                        shaderChainOverrideEnabled = draft.shaderChainOverrideEnabled?.let { false },
                                        shaderChainPreset = ""
                                    )
                                    val runtimePreset = withContext(Dispatchers.IO) {
                                        com.sbro.emucored.core.CoreConfig.shaderChainPresetPath()
                                    }
                                    if (removed.contains(runtimePreset)) runCatching {
                                        com.sbro.emucored.core.CoreConfig.setShaderChain(false, "")
                                    }
                                    shaderPresets = runCatching {
                                        withContext(Dispatchers.IO) { shaderRepository.listPresets() }
                                    }.getOrElse { shaderPresets.filterNot { removed.contains(it.absolutePath) } }
                                    profiles = runCatching {
                                        profileMutationMutex.withLock { withContext(Dispatchers.IO) { repository.getAll() } }
                                    }.getOrDefault(profiles)
                                }
                            }
                        },
                        onOpenControlsLayoutEditor = {
                            if (isOpeningGameTool) return@GameSettingsManagerEditorPanel
                            isOpeningGameTool = true
                            scope.launch {
                                val savedProfiles = runCatching { persistDraft(draft) }.getOrNull()
                                if (savedProfiles != null) {
                                    profiles = savedProfiles
                                    onOpenControlsLayoutEditor(game)
                                } else {
                                    isOpeningGameTool = false
                                    toast(controlsLayoutSaveFailure)
                                }
                            }
                        },
                        onDraftChange = { draft = it },
                        onOpenTextureManager = if (onOpenTextureManager != null && TexturePackIdentity.supports(game.platform)) {
                            {
                                if (!isOpeningGameTool) {
                                    isOpeningGameTool = true
                                    scope.launch {
                                        try {
                                            profiles = persistDraft(draft)
                                            onOpenTextureManager(game)
                                        } catch (cancelled: kotlinx.coroutines.CancellationException) {
                                            throw cancelled
                                        } catch (_: Exception) {
                                            isOpeningGameTool = false
                                            toast(context.getString(R.string.game_settings_manager_save_failure))
                                        }
                                    }
                                }
                            }
                        } else null,
                        onOpenGpuDriver = if (onOpenGpuDriver != null && com.sbro.emucored.core.GpuDriverSupport.canUse(
                                game.platform.console,
                                if (game.platform.console in setOf(ConsolePlatform.GAMECUBE, ConsolePlatform.WII))
                                    com.sbro.emucored.core.platform.CoreOptionSchema.resolve(game.platform.console,
                                        coreOptionPreferences.globalOptions(game.platform.console), draft.coreOptions)["graphics_backend"] == "vulkan"
                                else draft.renderer == com.sbro.emucored.core.RendererDefaults.VULKAN,
                                customDriversSupported
                            )) {
                            {
                                if (!isOpeningGameTool) {
                                    isOpeningGameTool = true
                                    scope.launch {
                                        try {
                                            profiles = persistDraft(draft)
                                            onOpenGpuDriver(game)
                                        } catch (cancelled: kotlinx.coroutines.CancellationException) {
                                            throw cancelled
                                        } catch (_: Exception) {
                                            isOpeningGameTool = false
                                            toast(context.getString(R.string.game_settings_manager_save_failure))
                                        }
                                    }
                                }
                            }
                        } else null
                    )
                }
            }
        } else {
            item {
                Surface(
                    modifier = Modifier.fillMaxWidth(),
                    shape = neonShape(20.dp),
                    tonalElevation = 1.dp,
                    shadowElevation = 3.dp,
                    color = MaterialTheme.colorScheme.surface,
                    border = BorderStroke(
                        width = 1.dp,
                        color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.7f)
                    )
                ) {
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(22.dp),
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.spacedBy(10.dp)
                    ) {
                        Text(
                            text = stringResource(R.string.game_settings_manager_empty_title),
                            style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                            color = MaterialTheme.colorScheme.onSurface,
                            textAlign = TextAlign.Center
                        )
                        Text(
                            text = stringResource(R.string.game_settings_manager_empty_desc),
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                            textAlign = TextAlign.Center
                        )
                    }
                }
            }
        }
    }

    pendingDeleteProfile.value?.let { profile ->
        AlertDialog(
            onDismissRequest = { pendingDeleteProfile.value = null },
            title = { Text(stringResource(R.string.game_settings_manager_delete_title)) },
            text = {
                Text(
                    stringResource(
                        R.string.game_settings_manager_delete_desc,
                        profile.gameTitle
                    )
                )
            },
            confirmButton = {
                TextButton(
                    onClick = {
                        scope.launch {
                            profiles = withContext(Dispatchers.IO) {
                                repository.delete(profile.gameKey)
                                resetCoreOverrides(profile.gameKey)
                                repository.getAll()
                            }
                            pendingDeleteProfile.value = null
                        }
                    }
                ) {
                    Text(stringResource(R.string.delete))
                }
            },
            dismissButton = {
                TextButton(onClick = { pendingDeleteProfile.value = null }) {
                    Text(stringResource(R.string.cancel))
                }
            }
        )
    }

    if (showResetAllDialog.value) {
        AlertDialog(
            onDismissRequest = { showResetAllDialog.value = false },
            title = { Text(stringResource(R.string.game_settings_manager_reset_all_title)) },
            text = { Text(stringResource(R.string.game_settings_manager_reset_all_desc)) },
            confirmButton = {
                TextButton(
                    onClick = {
                        scope.launch {
                            profiles = withContext(Dispatchers.IO) {
                                repository.getAll().forEach { resetCoreOverrides(it.gameKey) }
                                repository.deleteAll()
                                repository.getAll()
                            }
                            showResetAllDialog.value = false
                        }
                    }
                ) {
                    Text(stringResource(R.string.game_settings_manager_reset_all_confirm))
                }
            },
            dismissButton = {
                TextButton(onClick = { showResetAllDialog.value = false }) {
                    Text(stringResource(R.string.cancel))
                }
            }
        )
    }
}

@Composable
private fun GamePickerCard(
    game: GameItem,
    selected: Boolean,
    hasProfile: Boolean,
    onClick: () -> Unit
) {
    Surface(
        modifier = Modifier
            .width(280.dp)
            .height(96.dp),
        shape = neonShape(22.dp),
        color = if (selected) {
            MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.62f)
        } else {
            MaterialTheme.colorScheme.surface
        },
        border = BorderStroke(
            width = if (selected) 2.dp else 1.dp,
            color = if (selected) {
                MaterialTheme.colorScheme.primary.copy(alpha = 0.78f)
            } else {
                MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.7f)
            }
        ),
        onClick = onClick
    ) {
        Row(
            modifier = Modifier
                .fillMaxSize()
                .padding(12.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            val is3dCover = isGenerated3dCover(game.coverArtPath)
            Surface(
                modifier = Modifier.width(48.dp).aspectRatio(
                    gameCoverAspectRatio(
                        game.coverArtPath,
                        com.sbro.emucored.ui.common.GameCoverAspectRatio
                    )
                ),
                shape = if (is3dCover) RectangleShape else neonShape(16.dp),
                color = if (is3dCover) androidx.compose.ui.graphics.Color.Transparent
                else MaterialTheme.colorScheme.primaryContainer.copy(alpha = 0.26f)
            ) {
                GameCoverArt(
                    coverPath = game.coverArtPath,
                    fallbackTitle = game.title,
                    modifier = Modifier
                        .fillMaxSize()
                        .clip(if (is3dCover) RectangleShape else neonShape(16.dp)),
                    contentScale = gameCoverContentScale(game.coverArtPath, ContentScale.Fit)
                )
            }
            Column(
                modifier = Modifier.weight(1f),
                verticalArrangement = Arrangement.spacedBy(4.dp)
            ) {
                Text(
                    text = game.title,
                    style = MaterialTheme.typography.titleMedium.copy(fontWeight = FontWeight.Bold),
                    color = if (selected) MaterialTheme.colorScheme.onPrimaryContainer else MaterialTheme.colorScheme.onSurface,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                game.serial?.takeIf { it.isNotBlank() }?.let { serial ->
                    Text(
                        text = serial,
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
                if (hasProfile) {
                    Text(
                        text = stringResource(R.string.game_settings_manager_profile_active_short),
                        style = MaterialTheme.typography.labelMedium.copy(fontWeight = FontWeight.SemiBold),
                        color = MaterialTheme.colorScheme.primary
                    )
                }
            }
        }
    }
}

@Composable
private fun GameSettingsManagerTabRow(
    supportsAudio: Boolean,
    selectedTab: GameSettingsManagerTab,
    onSelected: (GameSettingsManagerTab) -> Unit
) {
    FadingLazyRow(
        modifier = Modifier
            .fillMaxWidth()
            .tvFocusGroup(),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
        contentPadding = PaddingValues(
            start = ScreenHorizontalPadding,
            end = ScreenHorizontalPadding
        )
    ) {
        items(SupportedGameSettingsManagerTabs.filter { supportsAudio || it != GameSettingsManagerTab.Audio }, key = { it.name }) { tab ->
            val interactionSource = remember { MutableInteractionSource() }
            FilterChip(
                modifier = Modifier.tvGamepadFocusableCard(
                    shape = neonChipShape(),
                    interactionSource = interactionSource,
                    addFocusTarget = false
                ),
                shape = neonChipShape(),
                selected = selectedTab == tab,
                onClick = { onSelected(tab) },
                interactionSource = interactionSource,
                colors = premiumFilterChipColors(),
                label = {
                    Text(
                        text = when (tab) {
                            GameSettingsManagerTab.Core -> stringResource(R.string.settings_graphics_tab)
                            GameSettingsManagerTab.Runtime -> stringResource(R.string.game_settings_manager_tab_system)
                            GameSettingsManagerTab.Audio -> stringResource(R.string.settings_audio_tab)
                            GameSettingsManagerTab.Controls -> stringResource(R.string.settings_controls_tab)
                        }
                    )
                }
            )
        }
    }
}

@Composable
private fun GameSettingsManagerEditorPanel(
    game: GameItem,
    draft: PerGameSettings,
    defaultProfile: PerGameSettings,
    selectedTab: GameSettingsManagerTab,
    maxUpscaleMultiplier: Int,
    shaderPresets: List<RetroArchShaderPreset>,
    onRemoveShaderPresets: suspend (Set<String>) -> Boolean,
    onOpenControlsLayoutEditor: () -> Unit,
    onDraftChange: (PerGameSettings) -> Unit,
    onOpenTextureManager: (() -> Unit)? = null,
    onOpenGpuDriver: (() -> Unit)? = null
) {
    Column(
        modifier = Modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(16.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Column(
                modifier = Modifier.weight(1f),
                verticalArrangement = Arrangement.spacedBy(4.dp)
            ) {
                Text(
                    text = selectedTab.title(),
                    style = MaterialTheme.typography.headlineSmall.copy(fontWeight = FontWeight.Bold),
                    color = MaterialTheme.colorScheme.onBackground
                )
                Text(
                    text = stringResource(R.string.game_settings_manager_editor_desc),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant
                )
            }
        }
        if (selectedTab == GameSettingsManagerTab.Core && onOpenTextureManager != null) {
            ManagerActionButton(
                modifier = Modifier.fillMaxWidth(),
                icon = Icons.Rounded.FolderOpen,
                title = stringResource(R.string.shell_texture_manager),
                onClick = onOpenTextureManager
            )
        }
        if (selectedTab == GameSettingsManagerTab.Controls) {
            ManagerActionButton(
                modifier = Modifier.fillMaxWidth(),
                icon = Icons.Rounded.Tune,
                title = stringResource(R.string.game_settings_edit_controls),
                onClick = onOpenControlsLayoutEditor
            )
            Text(
                text = stringResource(R.string.game_settings_edit_controls_desc),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                modifier = Modifier.padding(horizontal = 4.dp)
            )
        }
        GameSettingsTabContent(
            capabilities = PlatformUiCapabilities.forGame(game.path, game.platform),
            draft = draft,
            defaultProfile = defaultProfile,
            selectedTab = selectedTab,
            maxUpscaleMultiplier = maxUpscaleMultiplier,
            shaderPresets = shaderPresets,
            onRemoveShaderPresets = onRemoveShaderPresets,
            onDraftChange = onDraftChange,
            onOpenGpuDriver = onOpenGpuDriver
        )
    }
}

@Composable
private fun GameSettingsTabContent(
    capabilities: PlatformUiCapabilities,
    draft: PerGameSettings,
    defaultProfile: PerGameSettings,
    selectedTab: GameSettingsManagerTab,
    maxUpscaleMultiplier: Int,
    shaderPresets: List<RetroArchShaderPreset>,
    onRemoveShaderPresets: suspend (Set<String>) -> Boolean,
    onDraftChange: (PerGameSettings) -> Unit,
    onOpenGpuDriver: (() -> Unit)? = null
) {
    val nativeUpscaleLabel = stringResource(R.string.settings_upscale_native)
    val context = LocalContext.current
    val preferences = remember(context) { AppPreferences(context) }
    val settingsSnapshot by preferences.settingsSnapshot.collectAsState(initial = SettingsSnapshot())
    val optionPreferences = remember(context) { CoreOptionPreferences(context) }
    val console = capabilities.platform.console
    val usesTypedOptions = console !in setOf(ConsolePlatform.N3DS, ConsolePlatform.NDS)
    val values = CoreOptionSchema.resolve(console, optionPreferences.globalOptions(console), draft.coreOptions)
    val typedCategory = when (selectedTab) {
        GameSettingsManagerTab.Core -> SettingsCategory.Graphics
        GameSettingsManagerTab.Runtime -> SettingsCategory.Emulation
        GameSettingsManagerTab.Audio -> SettingsCategory.Audio
        GameSettingsManagerTab.Controls -> SettingsCategory.Controls
    }
    val globalKeyboardMouseSettings by preferences.keyboardMouseSettings.collectAsState(
        initial = KeyboardMouseSettings()
    )
    Column(
        modifier = Modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(16.dp)
    ) {
        if (usesTypedOptions) TypedCoreOptionsSection(
            platform = console,
            category = typedCategory,
            values = values,
            onValueChange = { key, value ->
                onDraftChange(draft.copy(coreOptions = draft.coreOptions + (key to value)))
            },
            onReset = { key -> onDraftChange(draft.copy(coreOptions = draft.coreOptions - key)) },
            afterOption = { key ->
                if (key == "graphics_backend" && selectedTab == GameSettingsManagerTab.Core && onOpenGpuDriver != null)
                    GpuDriverManagerAction(onOpenGpuDriver)
            }
        )
        when (selectedTab) {
            GameSettingsManagerTab.Core -> if (!usesTypedOptions) {
                EditorSection(title = stringResource(R.string.game_settings_manager_section_profile)) {
                    SelectionRow(
                        title = stringResource(R.string.settings_renderer),
                        options = capabilities.rendererIds.map { renderer ->
                            renderer to stringResource(when (renderer) {
                                12 -> R.string.settings_renderer_opengl
                                13 -> R.string.settings_renderer_software
                                else -> R.string.settings_renderer_vulkan
                            })
                        },
                        selectedValue = capabilities.normalizeRenderer(draft.renderer),
                        onSelected = { onDraftChange(draft.copy(renderer = it)) },
                        helpText = stringResource(if (console == ConsolePlatform.NDS) R.string.legacy_help_ds_renderer else R.string.settings_help_renderer),
                        onResetToDefault = {
                            onDraftChange(draft.copy(renderer = capabilities.normalizeRenderer(defaultProfile.renderer)))
                        }
                    )
                    if (onOpenGpuDriver != null) GpuDriverManagerAction(onOpenGpuDriver)
                    // Internal resolution is the app-level per-game setting
                    // (draft.upscaleMultiplier) - the same value the in-game
                    // resolution selector edits. Exposing the raw core option
                    // here duplicated the
                    // setting: the manager showed the catalogue default (1x)
                    // while the game ran the in-game value, and a single edit
                    // here pinned a core-option override that shadowed the
                    // app-level value at launch forever.
                    if (capabilities.supportsInternalUpscaling(draft.renderer)) SelectionRow(
                        title = stringResource(R.string.settings_upscale),
                        options = buildUpscaleOptions(nativeUpscaleLabel, maxUpscaleMultiplier),
                        selectedValue = upscaleMultiplierKey(draft.upscaleMultiplier.coerceIn(1f, maxUpscaleMultiplier.toFloat())),
                        onSelected = { key ->
                            onDraftChange(draft.copy(upscaleMultiplier = upscaleKeyToMultiplier(key)))
                        },
                        helpText = stringResource(if (console == ConsolePlatform.NDS) R.string.legacy_help_ds_upscale else R.string.settings_help_upscale),
                        onResetToDefault = {
                            onDraftChange(
                                draft.copy(
                                    upscaleMultiplier = upscaleKeyToMultiplier(
                                        upscaleMultiplierKey(defaultProfile.upscaleMultiplier.coerceIn(1f, maxUpscaleMultiplier.toFloat()))
                                    )
                                )
                            )
                        }
                    ) else SettingsInlineNote(stringResource(R.string.settings_ds_software_native_resolution))
                    if (capabilities.supportsAzaharOptions) {
                        SelectionRow(
                            title = stringResource(R.string.settings_aspect_ratio),
                            options = listOf(
                                1 to stringResource(R.string.settings_aspect_ratio_auto),
                                2 to stringResource(R.string.settings_aspect_ratio_43),
                                3 to stringResource(R.string.settings_aspect_ratio_169),
                                0 to stringResource(R.string.emulation_aspect_stretch)
                            ),
                            selectedValue = draft.aspectRatio,
                            onSelected = { onDraftChange(draft.copy(aspectRatio = it)) },
                            helpText = stringResource(R.string.settings_help_aspect_ratio),
                            onResetToDefault = {
                                onDraftChange(draft.copy(aspectRatio = defaultProfile.aspectRatio))
                            }
                        )
                        SelectionRow(
                            title = stringResource(R.string.settings_display_crop),
                            options = DisplayCrop.PRESET_PIXELS.map { it to stringResource(R.string.settings_display_crop_pixels, it) },
                            selectedValue = draft.displayCrop.presetPixels,
                            onSelected = { onDraftChange(draft.copy(displayCrop = DisplayCrop.uniform(it))) },
                            helpText = stringResource(R.string.settings_display_crop_desc),
                            onResetToDefault = { onDraftChange(draft.copy(displayCrop = defaultProfile.displayCrop)) }
                        )
                        CoreOptionManagerRows(
                            options = AzaharCoreOptions.graphicsOptions(),
                            draft = draft,
                            onDraftChange = onDraftChange
                        )
                        val globalShaderPresetName = shaderPresets
                            .firstOrNull { it.absolutePath == settingsSnapshot.shaderChainPreset }
                            ?.label
                            ?.substringAfterLast('/')
                            ?: stringResource(R.string.settings_shader_preset_none)
                        val globalScopeLabel = stringResource(R.string.controls_editor_global_scope)
                        val globalValueLabel = stringResource(
                            R.string.emulation_shaders_global_value,
                            globalShaderPresetName
                        )
                        val useGlobalShaderLabel = "$globalScopeLabel · $globalValueLabel"
                        ShaderPresetSelector(
                            title = stringResource(R.string.settings_shader_preset),
                            presets = shaderPresets,
                        onRemove = onRemoveShaderPresets,
                            selectedPath = when (draft.shaderChainOverrideEnabled) {
                                null -> SHADER_PRESET_USE_GLOBAL
                                false -> ""
                                true -> draft.shaderChainPreset
                            },
                            onSelect = { selectedPath ->
                                onDraftChange(
                                    when (selectedPath) {
                                        SHADER_PRESET_USE_GLOBAL -> draft.copy(
                                            shaderChainOverrideEnabled = null,
                                            shaderChainPreset = ""
                                        )
                                        "" -> draft.copy(
                                            shaderChainOverrideEnabled = false,
                                            shaderChainPreset = ""
                                        )
                                        else -> draft.copy(
                                            shaderChainOverrideEnabled = true,
                                            shaderChainPreset = selectedPath
                                        )
                                    }
                                )
                            },
                            helpText = stringResource(R.string.settings_help_shader_preset),
                            leadingOptions = listOf(
                                SHADER_PRESET_USE_GLOBAL to useGlobalShaderLabel
                            ),
                            cardHorizontalPadding = 0.dp
                        )
                    }

                }

            }
            GameSettingsManagerTab.Runtime -> {
                EditorSection(title = stringResource(R.string.game_settings_manager_section_runtime)) {
                    if (capabilities.supportsAzaharOptions) {
                        ToggleRow(
                            title = stringResource(R.string.settings_frame_limit),
                            checked = draft.frameLimitEnabled,
                            onCheckedChange = { onDraftChange(draft.copy(frameLimitEnabled = it)) },
                            helpText = stringResource(R.string.settings_frame_limit_desc),
                            onResetToDefault = { onDraftChange(draft.copy(frameLimitEnabled = defaultProfile.frameLimitEnabled)) }
                        )
                        SelectionRow(
                            title = stringResource(R.string.settings_target_fps),
                            options = listOf(
                                0 to stringResource(R.string.settings_aspect_ratio_auto),
                                50 to "50 Hz",
                                60 to "60 Hz"
                            ),
                            selectedValue = draft.targetFps,
                            onSelected = { onDraftChange(draft.copy(targetFps = it)) },
                            helpText = stringResource(R.string.settings_target_fps_desc),
                            onResetToDefault = { onDraftChange(draft.copy(targetFps = defaultProfile.targetFps)) }
                        )
                    }
                    ToggleRow(
                        title = stringResource(R.string.settings_show_fps),
                        checked = draft.showFps,
                        onCheckedChange = { onDraftChange(draft.copy(showFps = it)) },
                        helpText = stringResource(R.string.settings_help_show_fps),
                        onResetToDefault = { onDraftChange(draft.copy(showFps = defaultProfile.showFps)) }
                    )
                    ToggleRow(
                        title = stringResource(R.string.emulation_auto_save_on_exit),
                        checked = draft.autoSaveOnExit,
                        onCheckedChange = { onDraftChange(draft.copy(autoSaveOnExit = it)) },
                        helpText = stringResource(R.string.emulation_auto_save_on_exit_desc),
                        onResetToDefault = {
                            onDraftChange(draft.copy(autoSaveOnExit = defaultProfile.autoSaveOnExit))
                        }
                    )
                    ToggleRow(
                        title = stringResource(R.string.emulation_auto_load_on_start),
                        checked = draft.autoLoadOnStart,
                        onCheckedChange = { onDraftChange(draft.copy(autoLoadOnStart = it)) },
                        helpText = stringResource(R.string.emulation_auto_load_on_start_desc),
                        onResetToDefault = {
                            onDraftChange(draft.copy(autoLoadOnStart = defaultProfile.autoLoadOnStart))
                        }
                    )
                    PerGameInterfaceSettingsRows(
                        group = PerGameInterfaceGroup.Session,
                        draft = draft,
                        defaultProfile = defaultProfile,
                        onDraftChange = onDraftChange
                    )
                }

                EditorSection(title = stringResource(R.string.emulation_performance_stats)) {
                    PerGameInterfaceSettingsRows(
                        group = PerGameInterfaceGroup.StatusOverlay,
                        draft = draft,
                        defaultProfile = defaultProfile,
                        onDraftChange = onDraftChange
                    )
                }

                if (capabilities.supportsAzaharOptions) {
                    EditorSection(title = stringResource(R.string.settings_core_cpu)) {
                        CoreOptionManagerRows(
                            options = AzaharCoreOptions.emulationOptions(),
                            draft = draft,
                            onDraftChange = onDraftChange
                        )
                    }
                }

            }
            GameSettingsManagerTab.Audio -> {
                if (capabilities.supportsAzaharOptions) {
                    EditorSection(title = stringResource(R.string.settings_audio_control)) {
                        ToggleRow(
                            title = stringResource(R.string.settings_audio_mute),
                            checked = draft.audioMuted,
                            onCheckedChange = { onDraftChange(draft.copy(audioMuted = it)) },
                            helpText = stringResource(R.string.settings_help_audio_mute),
                            onResetToDefault = {
                                onDraftChange(draft.copy(audioMuted = defaultProfile.audioMuted))
                            }
                        )
                        SliderRow(
                            title = stringResource(R.string.settings_audio_volume),
                            value = draft.audioVolume.toFloat(),
                            valueLabel = "${draft.audioVolume}%",
                            range = AudioDefaults.VOLUME_MIN.toFloat()..AudioDefaults.VOLUME_MAX.toFloat(),
                            steps = 0,
                            onValueChange = { onDraftChange(draft.copy(audioVolume = it.roundToInt())) },
                            helpText = stringResource(R.string.settings_help_audio_volume),
                            onResetToDefault = {
                                onDraftChange(draft.copy(audioVolume = defaultProfile.audioVolume))
                            }
                        )
                    }
                    EditorSection(title = stringResource(R.string.settings_audio_output)) {
                        SliderRow(
                            title = stringResource(R.string.settings_audio_output_latency),
                            value = draft.audioOutputLatencyMs.toFloat(),
                            valueLabel = "${draft.audioOutputLatencyMs} ms",
                            range = AudioDefaults.OUTPUT_LATENCY_MS_MIN.toFloat()..
                                AudioDefaults.OUTPUT_LATENCY_MS_MAX.toFloat(),
                            steps = 0,
                            onValueChange = { onDraftChange(draft.copy(audioOutputLatencyMs = it.roundToInt())) },
                            helpText = stringResource(R.string.settings_help_audio_output_latency),
                            onResetToDefault = {
                                onDraftChange(
                                    draft.copy(audioOutputLatencyMs = defaultProfile.audioOutputLatencyMs)
                                )
                            }
                        )
                        ToggleRow(
                            title = stringResource(R.string.settings_audio_minimal_latency),
                            checked = draft.audioMinimalOutputLatency,
                            onCheckedChange = { onDraftChange(draft.copy(audioMinimalOutputLatency = it)) },
                            helpText = stringResource(R.string.settings_help_audio_minimal_latency),
                            onResetToDefault = {
                                onDraftChange(
                                    draft.copy(
                                        audioMinimalOutputLatency = defaultProfile.audioMinimalOutputLatency
                                    )
                                )
                            }
                        )
                    }
                }

            }
            GameSettingsManagerTab.Controls -> {
                EditorSection(title = stringResource(R.string.settings_customization_touch_controls_section)) {
                    SelectionRow(
                        title = stringResource(R.string.settings_customization_touch_controls_style),
                        options = listOf(
                            -1 to stringResource(R.string.settings_use_global),
                            TouchControlVisualStyle.CLASSIC.preferenceValue to stringResource(R.string.settings_customization_touch_style_classic),
                            TouchControlVisualStyle.LEGACY.preferenceValue to stringResource(R.string.settings_customization_touch_style_glass),
                            TouchControlVisualStyle.MODERN.preferenceValue to stringResource(R.string.settings_customization_touch_style_neon),
                            TouchControlVisualStyle.ARCADE.preferenceValue to stringResource(R.string.settings_customization_touch_style_arcade),
                            TouchControlVisualStyle.MINIMAL.preferenceValue to stringResource(R.string.settings_customization_touch_style_minimal)
                        ),
                        selectedValue = draft.touchControlVisualStyle?.preferenceValue ?: -1,
                        onSelected = { value ->
                            onDraftChange(
                                draft.copy(
                                    touchControlVisualStyle = value.takeIf { it >= 0 }
                                        ?.let { TouchControlVisualStyle.fromPreference(it) }
                                )
                            )
                        },
                        helpText = stringResource(R.string.settings_customization_touch_controls_help),
                        onResetToDefault = { onDraftChange(draft.copy(touchControlVisualStyle = null)) }
                    )
                    SelectionRow(
                        title = stringResource(R.string.settings_customization_touch_press_effect),
                        options = listOf(
                            -1 to stringResource(R.string.settings_use_global),
                            TouchControlPressEffect.GROW.preferenceValue to stringResource(R.string.settings_customization_touch_press_effect_grow),
                            TouchControlPressEffect.SHRINK.preferenceValue to stringResource(R.string.settings_customization_touch_press_effect_shrink),
                            TouchControlPressEffect.SPRING.preferenceValue to stringResource(R.string.settings_customization_touch_press_effect_spring),
                            TouchControlPressEffect.GLOW.preferenceValue to stringResource(R.string.settings_customization_touch_press_effect_glow)
                        ),
                        selectedValue = draft.touchControlPressEffect?.preferenceValue ?: -1,
                        onSelected = { value ->
                            onDraftChange(
                                draft.copy(
                                    touchControlPressEffect = value.takeIf { it >= 0 }
                                        ?.let { TouchControlPressEffect.fromPreference(it) }
                                )
                            )
                        },
                        helpText = stringResource(R.string.settings_customization_touch_press_effect_help),
                        onResetToDefault = { onDraftChange(draft.copy(touchControlPressEffect = null)) }
                    )
                }
                EditorSection(title = stringResource(R.string.settings_touch_controls)) {
                    PerGameInterfaceSettingsRows(
                        group = PerGameInterfaceGroup.Overlay,
                        draft = draft,
                        defaultProfile = defaultProfile,
                        onDraftChange = onDraftChange
                    )
                }
                EditorSection(title = stringResource(R.string.settings_controls_tab)) {
                    if (capabilities.supportsAzaharOptions) {
                        ToggleRow(
                            title = stringResource(R.string.settings_racing_mode),
                            checked = draft.racingMode,
                            onCheckedChange = { onDraftChange(draft.copy(racingMode = it)) },
                            helpText = stringResource(R.string.settings_help_racing_mode),
                            onResetToDefault = { onDraftChange(draft.copy(racingMode = defaultProfile.racingMode)) }
                        )
                    }
                    if (capabilities.supportsAzaharOptions) {
                        StickyButtonsSelector(
                            selected = draft.stickyButtons,
                            onSelectionChange = { onDraftChange(draft.copy(stickyButtons = it)) },
                            helpText = stringResource(R.string.settings_help_sticky_buttons),
                            onResetToDefault = {
                                onDraftChange(draft.copy(stickyButtons = defaultProfile.stickyButtons))
                            }
                        )
                    }
                    if (capabilities.supportsAzaharOptions) {
                        ToggleRow(
                            title = stringResource(R.string.settings_touchscreen_left_stick),
                            checked = draft.touchscreenLeftStick,
                            onCheckedChange = { onDraftChange(draft.copy(touchscreenLeftStick = it)) },
                            helpText = stringResource(R.string.settings_help_touchscreen_left_stick),
                            onResetToDefault = {
                                onDraftChange(draft.copy(touchscreenLeftStick = defaultProfile.touchscreenLeftStick))
                            }
                        )
                        if (draft.touchscreenLeftStick) {
                            SliderRow(
                                title = stringResource(R.string.settings_touchscreen_left_stick_sensitivity),
                                value = draft.touchscreenLeftStickSensitivity.toFloat(),
                                valueLabel = "${draft.touchscreenLeftStickSensitivity}%",
                                range = AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN.toFloat()..
                                    AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX.toFloat(),
                                steps = AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX -
                                    AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN - 1,
                                onValueChange = {
                                    onDraftChange(draft.copy(touchscreenLeftStickSensitivity = it.roundToInt()))
                                },
                                helpText = stringResource(R.string.settings_help_touchscreen_left_stick_sensitivity),
                                onResetToDefault = {
                                    onDraftChange(
                                        draft.copy(
                                            touchscreenLeftStickSensitivity = defaultProfile.touchscreenLeftStickSensitivity
                                        )
                                    )
                                }
                            )
                        }
                        ToggleRow(
                            title = stringResource(R.string.settings_touchscreen_right_stick),
                            checked = draft.touchscreenRightStick,
                            onCheckedChange = { onDraftChange(draft.copy(touchscreenRightStick = it)) },
                            helpText = stringResource(R.string.settings_help_touchscreen_right_stick),
                            onResetToDefault = { onDraftChange(draft.copy(touchscreenRightStick = defaultProfile.touchscreenRightStick)) }
                        )
                        if (draft.touchscreenRightStick) {
                            SliderRow(
                                title = stringResource(R.string.settings_touchscreen_right_stick_sensitivity),
                                value = draft.touchscreenRightStickSensitivity.toFloat(),
                                valueLabel = "${draft.touchscreenRightStickSensitivity}%",
                                range = AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN.toFloat()..
                                    AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX.toFloat(),
                                steps = AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MAX -
                                    AppPreferences.TOUCHSCREEN_RIGHT_STICK_SENSITIVITY_MIN - 1,
                                onValueChange = {
                                    onDraftChange(draft.copy(touchscreenRightStickSensitivity = it.roundToInt()))
                                },
                                helpText = stringResource(R.string.settings_help_touchscreen_right_stick_sensitivity),
                                onResetToDefault = {
                                    onDraftChange(
                                        draft.copy(
                                            touchscreenRightStickSensitivity = defaultProfile.touchscreenRightStickSensitivity
                                        )
                                    )
                                }
                            )
                        }
                    }
                    ToggleRow(
                        title = stringResource(R.string.settings_touch_haptics),
                        checked = draft.touchHaptics,
                        onCheckedChange = { onDraftChange(draft.copy(touchHaptics = it)) },
                        helpText = stringResource(R.string.settings_help_touch_haptics),
                        onResetToDefault = { onDraftChange(draft.copy(touchHaptics = defaultProfile.touchHaptics)) }
                    )
                    SelectionRow(
                        title = stringResource(R.string.settings_touch_haptics_preset),
                        options = touchHapticsPresetOptions(),
                        selectedValue = draft.touchHapticsPreset,
                        onSelected = { onDraftChange(draft.copy(touchHapticsPreset = it)) },
                        helpText = stringResource(R.string.settings_help_touch_haptics_preset),
                        onResetToDefault = { onDraftChange(draft.copy(touchHapticsPreset = defaultProfile.touchHapticsPreset)) }
                    )
                    if (capabilities.supportsAzaharOptions) {
                        SelectionRow(
                            title = stringResource(R.string.settings_gyro_mode),
                            options = gyroModeOptions(),
                            selectedValue = draft.gyroMode,
                            onSelected = { onDraftChange(draft.copy(gyroMode = it)) },
                            helpText = stringResource(R.string.settings_help_gyro_mode),
                            onResetToDefault = { onDraftChange(draft.copy(gyroMode = defaultProfile.gyroMode)) }
                        )
                        if (draft.gyroMode != AppPreferences.GYRO_MODE_OFF) {
                            SliderRow(stringResource(R.string.settings_gyro_sensitivity), draft.gyroSensitivity.toFloat(), "${draft.gyroSensitivity}%", 25f..300f, 10, { onDraftChange(draft.copy(gyroSensitivity = it.roundToInt())) }, helpText = stringResource(R.string.settings_help_gyro_sensitivity), onResetToDefault = { onDraftChange(draft.copy(gyroSensitivity = defaultProfile.gyroSensitivity)) })
                            SliderRow(stringResource(R.string.settings_gyro_smoothing), draft.gyroSmoothing.toFloat(), "${draft.gyroSmoothing}%", 0f..90f, 8, { onDraftChange(draft.copy(gyroSmoothing = it.roundToInt())) }, helpText = stringResource(R.string.settings_help_gyro_smoothing), onResetToDefault = { onDraftChange(draft.copy(gyroSmoothing = defaultProfile.gyroSmoothing)) })
                            ToggleRow(stringResource(R.string.settings_gyro_invert_x), draft.gyroInvertX, { onDraftChange(draft.copy(gyroInvertX = it)) }, helpText = stringResource(R.string.settings_help_gyro_invert_x), onResetToDefault = { onDraftChange(draft.copy(gyroInvertX = defaultProfile.gyroInvertX)) })
                            if (draft.gyroMode == AppPreferences.GYRO_MODE_AIM) {
                                ToggleRow(stringResource(R.string.settings_gyro_invert_y), draft.gyroInvertY, { onDraftChange(draft.copy(gyroInvertY = it)) }, helpText = stringResource(R.string.settings_help_gyro_invert_y), onResetToDefault = { onDraftChange(draft.copy(gyroInvertY = defaultProfile.gyroInvertY)) })
                            }
                        }
                    }
                    ToggleRow(
                        title = stringResource(R.string.settings_gamepad_button_haptics),
                        checked = draft.gamepadButtonHaptics,
                        onCheckedChange = { onDraftChange(draft.copy(gamepadButtonHaptics = it)) },
                        helpText = stringResource(R.string.settings_help_gamepad_button_haptics),
                        onResetToDefault = { onDraftChange(draft.copy(gamepadButtonHaptics = defaultProfile.gamepadButtonHaptics)) }
                    )
                    if (capabilities.supportsAnalogControls) SliderRow(
                        title = stringResource(R.string.settings_gamepad_stick_deadzone),
                        value = draft.gamepadStickDeadzone.toFloat(),
                        valueLabel = "${draft.gamepadStickDeadzone}%",
                        range = 0f..35f,
                        steps = 34,
                        onValueChange = { onDraftChange(draft.copy(gamepadStickDeadzone = it.roundToInt())) },
                        helpText = stringResource(R.string.settings_help_gamepad_stick_deadzone),
                        onResetToDefault = { onDraftChange(draft.copy(gamepadStickDeadzone = defaultProfile.gamepadStickDeadzone)) }
                    )
                    if (capabilities.supportsAnalogControls) SliderRow(
                        title = stringResource(R.string.settings_gamepad_left_stick_sensitivity),
                        value = draft.gamepadLeftStickSensitivity.toFloat(),
                        valueLabel = "${draft.gamepadLeftStickSensitivity}%",
                        range = 50f..200f,
                        steps = 149,
                        onValueChange = { onDraftChange(draft.copy(gamepadLeftStickSensitivity = it.roundToInt())) },
                        helpText = stringResource(R.string.settings_help_gamepad_left_stick_sensitivity),
                        onResetToDefault = { onDraftChange(draft.copy(gamepadLeftStickSensitivity = defaultProfile.gamepadLeftStickSensitivity)) }
                    )
                    if (capabilities.supportsAnalogControls) SliderRow(
                        title = stringResource(R.string.settings_gamepad_right_stick_sensitivity),
                        value = draft.gamepadRightStickSensitivity.toFloat(),
                        valueLabel = "${draft.gamepadRightStickSensitivity}%",
                        range = 50f..200f,
                        steps = 149,
                        onValueChange = { onDraftChange(draft.copy(gamepadRightStickSensitivity = it.roundToInt())) },
                        helpText = stringResource(R.string.settings_help_gamepad_right_stick_sensitivity),
                        onResetToDefault = { onDraftChange(draft.copy(gamepadRightStickSensitivity = defaultProfile.gamepadRightStickSensitivity)) }
                    )
                    if (capabilities.supportsAnalogControls) SliderRow(
                        title = stringResource(R.string.settings_gamepad_left_stick_negative_deadzone),
                        value = draft.gamepadLeftStickNegativeDeadzone.toFloat(),
                        valueLabel = "${draft.gamepadLeftStickNegativeDeadzone}%",
                        range = 0f..AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX.toFloat(),
                        steps = AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX - 1,
                        onValueChange = { onDraftChange(draft.copy(gamepadLeftStickNegativeDeadzone = it.roundToInt())) },
                        helpText = stringResource(R.string.settings_help_gamepad_stick_negative_deadzone),
                        onResetToDefault = { onDraftChange(draft.copy(gamepadLeftStickNegativeDeadzone = defaultProfile.gamepadLeftStickNegativeDeadzone)) }
                    )
                    if (capabilities.supportsAnalogControls) SliderRow(
                        title = stringResource(R.string.settings_gamepad_right_stick_negative_deadzone),
                        value = draft.gamepadRightStickNegativeDeadzone.toFloat(),
                        valueLabel = "${draft.gamepadRightStickNegativeDeadzone}%",
                        range = 0f..AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX.toFloat(),
                        steps = AppPreferences.GAMEPAD_STICK_NEGATIVE_DEADZONE_MAX - 1,
                        onValueChange = { onDraftChange(draft.copy(gamepadRightStickNegativeDeadzone = it.roundToInt())) },
                        helpText = stringResource(R.string.settings_help_gamepad_stick_negative_deadzone),
                        onResetToDefault = { onDraftChange(draft.copy(gamepadRightStickNegativeDeadzone = defaultProfile.gamepadRightStickNegativeDeadzone)) }
                    )
                    if (capabilities.supportsAnalogControls) SliderRow(
                        title = stringResource(R.string.settings_gamepad_left_stick_anti_deadzone),
                        value = draft.gamepadLeftStickAntiDeadzone.toFloat(),
                        valueLabel = "${draft.gamepadLeftStickAntiDeadzone}%",
                        range = 0f..AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX.toFloat(),
                        steps = AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX - 1,
                        onValueChange = { onDraftChange(draft.copy(gamepadLeftStickAntiDeadzone = it.roundToInt())) },
                        helpText = stringResource(R.string.settings_help_gamepad_stick_anti_deadzone),
                        onResetToDefault = { onDraftChange(draft.copy(gamepadLeftStickAntiDeadzone = defaultProfile.gamepadLeftStickAntiDeadzone)) }
                    )
                    if (capabilities.supportsAnalogControls) SliderRow(
                        title = stringResource(R.string.settings_gamepad_right_stick_anti_deadzone),
                        value = draft.gamepadRightStickAntiDeadzone.toFloat(),
                        valueLabel = "${draft.gamepadRightStickAntiDeadzone}%",
                        range = 0f..AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX.toFloat(),
                        steps = AppPreferences.GAMEPAD_STICK_ANTI_DEADZONE_MAX - 1,
                        onValueChange = { onDraftChange(draft.copy(gamepadRightStickAntiDeadzone = it.roundToInt())) },
                        helpText = stringResource(R.string.settings_help_gamepad_stick_anti_deadzone),
                        onResetToDefault = { onDraftChange(draft.copy(gamepadRightStickAntiDeadzone = defaultProfile.gamepadRightStickAntiDeadzone)) }
                    )
                    if (capabilities.supportsAnalogControls) SliderRow(
                        title = stringResource(R.string.settings_gamepad_left_stick_curve),
                        value = draft.gamepadLeftStickCurve.toFloat(),
                        valueLabel = "${draft.gamepadLeftStickCurve}%",
                        range = AppPreferences.GAMEPAD_STICK_CURVE_MIN.toFloat()..AppPreferences.GAMEPAD_STICK_CURVE_MAX.toFloat(),
                        steps = AppPreferences.GAMEPAD_STICK_CURVE_MAX - AppPreferences.GAMEPAD_STICK_CURVE_MIN - 1,
                        onValueChange = { onDraftChange(draft.copy(gamepadLeftStickCurve = it.roundToInt())) },
                        helpText = stringResource(R.string.settings_help_gamepad_stick_curve),
                        onResetToDefault = { onDraftChange(draft.copy(gamepadLeftStickCurve = defaultProfile.gamepadLeftStickCurve)) }
                    )
                    if (capabilities.supportsAnalogControls) SliderRow(
                        title = stringResource(R.string.settings_gamepad_right_stick_curve),
                        value = draft.gamepadRightStickCurve.toFloat(),
                        valueLabel = "${draft.gamepadRightStickCurve}%",
                        range = AppPreferences.GAMEPAD_STICK_CURVE_MIN.toFloat()..AppPreferences.GAMEPAD_STICK_CURVE_MAX.toFloat(),
                        steps = AppPreferences.GAMEPAD_STICK_CURVE_MAX - AppPreferences.GAMEPAD_STICK_CURVE_MIN - 1,
                        onValueChange = { onDraftChange(draft.copy(gamepadRightStickCurve = it.roundToInt())) },
                        helpText = stringResource(R.string.settings_help_gamepad_stick_curve),
                        onResetToDefault = { onDraftChange(draft.copy(gamepadRightStickCurve = defaultProfile.gamepadRightStickCurve)) }
                    )
                }
                PerGameInputRemapItem(gameKey = draft.gameKey, platform = console)
                PerGameControlFeelItem(gameKey = draft.gameKey)

                if (capabilities.supportsAzaharOptions) {
                    EditorSection(title = stringResource(R.string.settings_core_input)) {
                        CoreOptionManagerRows(
                            options = AzaharCoreOptions.controlsOptions(),
                            draft = draft,
                            onDraftChange = onDraftChange
                        )
                    }
                }
                PerGameKeyboardMouseSettingsSection(
                    consolePolicy = com.sbro.emucored.ui.common.ConsoleOverlayPolicy.forPlatform(console,
                        com.sbro.emucored.core.platform.session.AdditionalConsoleSession.activeWiiControllerProfile.takeIf {
                            com.sbro.emucored.core.platform.session.AdditionalConsoleSession.activeIdentityPath == draft.gameKey
                        } ?: values["wii_profile"] ?: "nunchuk"),
                    override = draft.keyboardMouse,
                    globalSettings = globalKeyboardMouseSettings,
                    onOverrideChange = { keyboardMouse ->
                        onDraftChange(draft.copy(keyboardMouse = keyboardMouse))
                    }
                )
            }
        }
    }
}

@Composable
private fun TypedCoreOptionsSection(
    platform: ConsolePlatform,
    category: SettingsCategory,
    values: Map<String, String>,
    onValueChange: (String, String) -> Unit,
    onReset: (String) -> Unit,
    afterOption: (@Composable (String) -> Unit)? = null
) {
    val options = remember(platform, category) {
        CoreOptionSchema.options(platform).filter { it.category == category }
    }
    if (options.isEmpty()) return
    EditorSection(title = consolePlatformLabel(platform)) {
        options.forEach { option ->
            TypedCoreOptionRow(
                platform = platform,
                option = option,
                value = values[option.key]?.takeIf(option::accepts) ?: option.defaultValue,
                onValueChange = onValueChange,
                onReset = onReset
            )
            afterOption?.invoke(option.key)
        }
    }
}

@Composable
private fun GpuDriverManagerAction(onClick: () -> Unit) {
    ManagerActionButton(
        modifier = Modifier.fillMaxWidth(),
        icon = Icons.Rounded.Tune,
        title = stringResource(R.string.settings_gpu_driver_manage),
        onClick = onClick
    )
}

@Composable
private fun TypedCoreOptionRow(
    platform: ConsolePlatform,
    option: CoreOptionDefinition,
    value: String,
    onValueChange: (String, String) -> Unit,
    onReset: (String) -> Unit
) {
    val title = coreOptionTitle(option)
    val help = coreOptionHelpText(platform, option)
    val reset = { onReset(option.key) }
    val isToggle = option.values.toSet() == setOf("true", "false") ||
        option.values.toSet() == setOf("ON", "OFF")
    when {
        isToggle -> ToggleRow(
            title = title,
            checked = value == "true" || value == "ON",
            onCheckedChange = { enabled ->
                onValueChange(
                    option.key,
                    if (option.values.contains("true")) enabled.toString() else if (enabled) "ON" else "OFF"
                )
            },
            helpText = help,
            onResetToDefault = reset
        )
        option.values.size > 20 -> {
            val selectedIndex = option.values.indexOf(value).coerceAtLeast(0)
            SliderRow(
                title = title,
                value = selectedIndex.toFloat(),
                valueLabel = coreOptionNumericValue(option.key, value),
                range = 0f..option.values.lastIndex.toFloat(),
                steps = option.values.size - 2,
                valueLabelForValue = { sliderValue ->
                    coreOptionNumericValue(
                        option.key,
                        option.values[sliderValue.roundToInt().coerceIn(option.values.indices)]
                    )
                },
                onValueChange = { sliderValue ->
                    onValueChange(
                        option.key,
                        option.values[sliderValue.roundToInt().coerceIn(option.values.indices)]
                    )
                },
                helpText = help,
                onResetToDefault = reset
            )
        }
        else -> SelectionRow(
            title = title,
            options = option.values.mapIndexed { index, choice ->
                index to coreOptionValue(choice, option.key)
            },
            selectedValue = option.values.indexOf(value).coerceAtLeast(0),
            onSelected = { index ->
                option.values.getOrNull(index)?.let { onValueChange(option.key, it) }
            },
            helpText = help,
            onResetToDefault = reset
        )
    }
}

private enum class PerGameInterfaceGroup { Overlay, StatusOverlay, Session }

/** Rows for the game's interface overrides; each edits the effective draft, which is saved sparsely. */
@Composable
private fun PerGameInterfaceSettingsRows(
    group: PerGameInterfaceGroup,
    draft: PerGameSettings,
    defaultProfile: PerGameSettings,
    onDraftChange: (PerGameSettings) -> Unit
) {
    val base = defaultProfile.interfaceSettings ?: PerGameInterfaceSettings()
    val current = draft.interfaceSettings ?: base
    fun update(settings: PerGameInterfaceSettings) = onDraftChange(draft.copy(interfaceSettings = settings.sanitized()))
    when (group) {
        PerGameInterfaceGroup.Overlay -> {
            ToggleRow(
                title = stringResource(R.string.emulation_show_controls),
                checked = current.overlayShow,
                onCheckedChange = { update(current.copy(overlayShow = it)) },
                onResetToDefault = { update(current.copy(overlayShow = base.overlayShow)) }
            )
            ToggleRow(
                title = stringResource(R.string.settings_gamepad_hide_overlay),
                checked = current.hideOverlayOnGamepad,
                onCheckedChange = { update(current.copy(hideOverlayOnGamepad = it)) },
                helpText = stringResource(R.string.settings_help_hide_overlay_on_gamepad),
                onResetToDefault = { update(current.copy(hideOverlayOnGamepad = base.hideOverlayOnGamepad)) }
            )
            SliderRow(
                title = stringResource(R.string.settings_overlay_scale),
                value = current.overlayScale.toFloat(),
                valueLabel = "${current.overlayScale}%",
                range = PerGameInterfaceSettings.OVERLAY_SCALE_MIN.toFloat()..PerGameInterfaceSettings.OVERLAY_SCALE_MAX.toFloat(),
                steps = PerGameInterfaceSettings.OVERLAY_SCALE_MAX - PerGameInterfaceSettings.OVERLAY_SCALE_MIN - 1,
                onValueChange = { update(current.copy(overlayScale = it.roundToInt())) },
                valueLabelForValue = { "${it.roundToInt()}%" },
                helpText = stringResource(R.string.settings_help_overlay_scale),
                onResetToDefault = { update(current.copy(overlayScale = base.overlayScale)) }
            )
            SliderRow(
                title = stringResource(R.string.settings_overlay_opacity),
                value = current.overlayOpacity.toFloat(),
                valueLabel = "${current.overlayOpacity}%",
                range = AppPreferences.OVERLAY_OPACITY_MIN.toFloat()..AppPreferences.OVERLAY_OPACITY_MAX.toFloat(),
                steps = AppPreferences.OVERLAY_OPACITY_MAX - AppPreferences.OVERLAY_OPACITY_MIN - 1,
                onValueChange = { update(current.copy(overlayOpacity = it.roundToInt())) },
                valueLabelForValue = { "${it.roundToInt()}%" },
                helpText = stringResource(R.string.settings_help_overlay_opacity),
                onResetToDefault = { update(current.copy(overlayOpacity = base.overlayOpacity)) }
            )
            SliderRow(
                title = stringResource(R.string.settings_left_stick_sensitivity),
                value = current.leftStickSensitivity.toFloat(),
                valueLabel = "${current.leftStickSensitivity}%",
                range = PerGameInterfaceSettings.STICK_SENSITIVITY_MIN.toFloat()..PerGameInterfaceSettings.STICK_SENSITIVITY_MAX.toFloat(),
                steps = PerGameInterfaceSettings.STICK_SENSITIVITY_MAX - PerGameInterfaceSettings.STICK_SENSITIVITY_MIN - 1,
                onValueChange = { update(current.copy(leftStickSensitivity = it.roundToInt())) },
                valueLabelForValue = { "${it.roundToInt()}%" },
                helpText = stringResource(R.string.settings_help_left_stick_sensitivity),
                onResetToDefault = { update(current.copy(leftStickSensitivity = base.leftStickSensitivity)) }
            )
            SliderRow(
                title = stringResource(R.string.settings_right_stick_sensitivity),
                value = current.rightStickSensitivity.toFloat(),
                valueLabel = "${current.rightStickSensitivity}%",
                range = PerGameInterfaceSettings.STICK_SENSITIVITY_MIN.toFloat()..PerGameInterfaceSettings.STICK_SENSITIVITY_MAX.toFloat(),
                steps = PerGameInterfaceSettings.STICK_SENSITIVITY_MAX - PerGameInterfaceSettings.STICK_SENSITIVITY_MIN - 1,
                onValueChange = { update(current.copy(rightStickSensitivity = it.roundToInt())) },
                valueLabelForValue = { "${it.roundToInt()}%" },
                helpText = stringResource(R.string.settings_help_right_stick_sensitivity),
                onResetToDefault = { update(current.copy(rightStickSensitivity = base.rightStickSensitivity)) }
            )
            ToggleRow(
                title = stringResource(R.string.settings_invert_left_stick),
                checked = current.invertLeftStick,
                onCheckedChange = { update(current.copy(invertLeftStick = it)) },
                helpText = stringResource(R.string.settings_help_invert_left_stick),
                onResetToDefault = { update(current.copy(invertLeftStick = base.invertLeftStick)) }
            )
            ToggleRow(
                title = stringResource(R.string.settings_invert_left_stick_horizontal),
                checked = current.invertLeftStickHorizontal,
                onCheckedChange = { update(current.copy(invertLeftStickHorizontal = it)) },
                helpText = stringResource(R.string.settings_help_invert_left_stick_horizontal),
                onResetToDefault = { update(current.copy(invertLeftStickHorizontal = base.invertLeftStickHorizontal)) }
            )
            ToggleRow(
                title = stringResource(R.string.settings_invert_right_stick),
                checked = current.invertRightStick,
                onCheckedChange = { update(current.copy(invertRightStick = it)) },
                helpText = stringResource(R.string.settings_help_invert_right_stick),
                onResetToDefault = { update(current.copy(invertRightStick = base.invertRightStick)) }
            )
            ToggleRow(
                title = stringResource(R.string.settings_invert_right_stick_horizontal),
                checked = current.invertRightStickHorizontal,
                onCheckedChange = { update(current.copy(invertRightStickHorizontal = it)) },
                helpText = stringResource(R.string.settings_help_invert_right_stick_horizontal),
                onResetToDefault = { update(current.copy(invertRightStickHorizontal = base.invertRightStickHorizontal)) }
            )
        }
        PerGameInterfaceGroup.StatusOverlay -> {
            SelectionRow(
                title = stringResource(R.string.settings_fps_overlay_position),
                options = listOf(
                    AppPreferences.FPS_OVERLAY_CORNER_TOP_LEFT to stringResource(R.string.settings_fps_overlay_corner_top_left),
                    AppPreferences.FPS_OVERLAY_CORNER_TOP_RIGHT to stringResource(R.string.settings_fps_overlay_corner_top_right),
                    AppPreferences.FPS_OVERLAY_CORNER_BOTTOM_LEFT to stringResource(R.string.settings_fps_overlay_corner_bottom_left),
                    AppPreferences.FPS_OVERLAY_CORNER_BOTTOM_RIGHT to stringResource(R.string.settings_fps_overlay_corner_bottom_right)
                ),
                selectedValue = current.fpsOverlayCorner,
                onSelected = { update(current.copy(fpsOverlayCorner = it)) },
                onResetToDefault = { update(current.copy(fpsOverlayCorner = base.fpsOverlayCorner)) }
            )
            SliderRow(
                title = stringResource(R.string.settings_fps_overlay_scale),
                value = current.fpsOverlayScale.toFloat(),
                valueLabel = "${current.fpsOverlayScale}%",
                range = AppPreferences.MIN_FPS_OVERLAY_SCALE.toFloat()..AppPreferences.MAX_FPS_OVERLAY_SCALE.toFloat(),
                steps = AppPreferences.MAX_FPS_OVERLAY_SCALE - AppPreferences.MIN_FPS_OVERLAY_SCALE - 1,
                onValueChange = { update(current.copy(fpsOverlayScale = it.roundToInt())) },
                valueLabelForValue = { "${it.roundToInt()}%" },
                helpText = stringResource(R.string.settings_help_fps_overlay_scale),
                onResetToDefault = { update(current.copy(fpsOverlayScale = base.fpsOverlayScale)) }
            )
            BitmaskSelectionRow(
                title = stringResource(R.string.settings_fps_overlay_metrics),
                options = managerFpsOverlayMetricOptions(),
                selectedMask = current.fpsOverlayMetrics,
                onToggle = { metric -> update(current.copy(fpsOverlayMetrics = current.fpsOverlayMetrics xor metric)) },
                helpText = stringResource(R.string.settings_help_fps_overlay_metrics),
                onResetToDefault = { update(current.copy(fpsOverlayMetrics = base.fpsOverlayMetrics)) }
            )
        }
        PerGameInterfaceGroup.Session -> {
            ToggleRow(
                title = stringResource(R.string.settings_keep_screen_on),
                checked = current.keepScreenOn,
                onCheckedChange = { update(current.copy(keepScreenOn = it)) },
                helpText = stringResource(R.string.settings_help_keep_screen_on),
                onResetToDefault = { update(current.copy(keepScreenOn = base.keepScreenOn)) }
            )
            ToggleRow(
                title = stringResource(R.string.emulation_auto_save_title),
                checked = current.autoSaveEnabled,
                onCheckedChange = { update(current.copy(autoSaveEnabled = it)) },
                helpText = stringResource(R.string.emulation_help_auto_save),
                onResetToDefault = { update(current.copy(autoSaveEnabled = base.autoSaveEnabled)) }
            )
            if (current.autoSaveEnabled) {
                val minutesSuffix = stringResource(R.string.emulation_auto_save_interval_suffix)
                SliderRow(
                    title = stringResource(R.string.emulation_auto_save_interval_label),
                    value = current.autoSaveIntervalMinutes.toFloat(),
                    valueLabel = "${current.autoSaveIntervalMinutes} $minutesSuffix",
                    range = PerGameInterfaceSettings.AUTO_SAVE_INTERVAL_MIN.toFloat()..PerGameInterfaceSettings.AUTO_SAVE_INTERVAL_MAX.toFloat(),
                    steps = PerGameInterfaceSettings.AUTO_SAVE_INTERVAL_MAX - PerGameInterfaceSettings.AUTO_SAVE_INTERVAL_MIN - 1,
                    onValueChange = { update(current.copy(autoSaveIntervalMinutes = it.roundToInt())) },
                    valueLabelForValue = { "${it.roundToInt()} $minutesSuffix" },
                    helpText = stringResource(R.string.emulation_help_auto_save_interval),
                    onResetToDefault = { update(current.copy(autoSaveIntervalMinutes = base.autoSaveIntervalMinutes)) }
                )
            }
        }
    }
}

@Composable
private fun managerFpsOverlayMetricOptions(): List<Pair<Int, String>> = listOf(
    PerformanceOverlayMetrics.FPS to stringResource(R.string.settings_fps_metric_fps),
    PerformanceOverlayMetrics.SPEED to stringResource(R.string.settings_fps_metric_speed),
    PerformanceOverlayMetrics.RENDERER to stringResource(R.string.settings_fps_metric_renderer),
    PerformanceOverlayMetrics.FRAME_TIME to stringResource(R.string.settings_fps_metric_frame_time),
    PerformanceOverlayMetrics.RESOLUTION to stringResource(R.string.settings_fps_metric_resolution),
    PerformanceOverlayMetrics.HOST_CPU to stringResource(R.string.settings_fps_metric_host_cpu),
    PerformanceOverlayMetrics.AUDIO to stringResource(R.string.settings_fps_metric_audio)
)

@Composable
private fun EditorSection(
    title: String,
    content: @Composable () -> Unit
) {
    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        Text(
            text = title,
            style = MaterialTheme.typography.titleSmall.copy(fontWeight = FontWeight.Bold),
            color = MaterialTheme.colorScheme.onSurface
        )
        Surface(
            modifier = Modifier.fillMaxWidth(),
            shape = neonShape(22.dp),
            color = MaterialTheme.colorScheme.surface,
            tonalElevation = 2.dp,
            border = BorderStroke(
                width = 1.dp,
                color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.72f)
            )
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(GameSettingsSectionContentPadding),
                verticalArrangement = Arrangement.spacedBy(14.dp)
            ) {
                content()
            }
        }
    }
}

@Composable
private fun CoreOptionManagerRows(
    options: List<AzaharCoreOptions.Option>,
    draft: PerGameSettings,
    onDraftChange: (PerGameSettings) -> Unit
) {
    val context = LocalContext.current
    options.forEach { option ->
        val values = option.choices.map { it.value }
        val current = draft.coreOptions[option.key]
            ?: CoreOptionStore.value(option.key)
            ?: option.defaultValue
        val index = values.indexOf(current).let { if (it >= 0) it else 0 }
        val localized = AzaharCoreOptionLocalization.resolve(context, option)
        val title = localized.label
        val help = azaharCoreOptionHelpRes(option.key)?.let { stringResource(it) }
        if (option.isBooleanToggle) {
            ToggleRow(
                title = title,
                checked = option.isEnabled(current),
                onCheckedChange = { enabled ->
                    onDraftChange(draft.copy(coreOptions = draft.coreOptions + (option.key to option.valueForEnabled(enabled))))
                },
                helpText = help,
                onResetToDefault = {
                    onDraftChange(draft.copy(coreOptions = draft.coreOptions - option.key))
                }
            )
        } else {
            SelectionRow(
                title = title,
                options = localized.choices.mapIndexed { choiceIndex, choice ->
                    choiceIndex to choice.label
                },
                selectedValue = index,
                onSelected = { selected ->
                    values.getOrNull(selected)?.let { value ->
                        onDraftChange(draft.copy(coreOptions = draft.coreOptions + (option.key to value)))
                    }
                },
                helpText = help,
                onResetToDefault = {
                    onDraftChange(draft.copy(coreOptions = draft.coreOptions - option.key))
                }
            )
        }
    }
}

@Composable
private fun SelectionRow(
    title: String,
    options: List<Pair<Int, String>>,
    selectedValue: Int,
    onSelected: (Int) -> Unit,
    helpText: String? = null,
    onResetToDefault: (() -> Unit)? = null
) {
    val interactionSource = remember { MutableInteractionSource() }
    val context = LocalContext.current
    val resetToast = stringResource(R.string.settings_reset_to_default_toast)
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Row(
            modifier = Modifier.combinedClickable(
                interactionSource = interactionSource,
                indication = null,
                onClick = {},
                onLongClick = onResetToDefault?.let {
                    {
                        it()
                        Toast.makeText(context, resetToast, Toast.LENGTH_SHORT).show()
                    }
                }
            ),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Text(
                text = title,
                style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.SemiBold),
                color = MaterialTheme.colorScheme.onSurface,
                modifier = Modifier.weight(1f)
            )
            helpText?.let {
                SettingHelpButton(title = title, description = it)
            }
        }
        // Variants always scroll horizontally; the full-bleed modifier extends
        // the row past the section padding, while the padding stays on the
        // scrolling content so chips reach the card edges.
        FadingLazyRow(
            modifier = Modifier
                .fillMaxWidth()
                .sectionContentFullBleed(GameSettingsSectionContentPadding)
                .tvFocusGroup(),
            contentPadding = PaddingValues(horizontal = GameSettingsSectionContentPadding),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            items(options, key = { it.first }) { (value, label) ->
                val optionInteractionSource = remember { MutableInteractionSource() }
                FilterChip(
                    modifier = Modifier.tvGamepadFocusableCard(
                        shape = neonChipShape(),
                        interactionSource = optionInteractionSource,
                        addFocusTarget = false
                    ),
                    shape = neonChipShape(),
                    selected = selectedValue == value,
                    onClick = { onSelected(value) },
                    interactionSource = optionInteractionSource,
                    colors = premiumFilterChipColors(),
                    label = { Text(label) }
                )
            }
        }
    }
}

/** [SelectionRow] for bit flags: every chip toggles its own bit. */
@Composable
private fun BitmaskSelectionRow(
    title: String,
    options: List<Pair<Int, String>>,
    selectedMask: Int,
    onToggle: (Int) -> Unit,
    helpText: String? = null,
    onResetToDefault: (() -> Unit)? = null
) {
    val interactionSource = remember { MutableInteractionSource() }
    val context = LocalContext.current
    val resetToast = stringResource(R.string.settings_reset_to_default_toast)
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Row(
            modifier = Modifier.combinedClickable(
                interactionSource = interactionSource,
                indication = null,
                onClick = {},
                onLongClick = onResetToDefault?.let {
                    {
                        it()
                        Toast.makeText(context, resetToast, Toast.LENGTH_SHORT).show()
                    }
                }
            ),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Text(
                text = title,
                style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.SemiBold),
                color = MaterialTheme.colorScheme.onSurface,
                modifier = Modifier.weight(1f)
            )
            helpText?.let {
                SettingHelpButton(title = title, description = it)
            }
        }
        FadingLazyRow(
            modifier = Modifier
                .fillMaxWidth()
                .sectionContentFullBleed(GameSettingsSectionContentPadding)
                .tvFocusGroup(),
            contentPadding = PaddingValues(horizontal = GameSettingsSectionContentPadding),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            items(options, key = { it.first }) { (value, label) ->
                val optionInteractionSource = remember { MutableInteractionSource() }
                FilterChip(
                    modifier = Modifier.tvGamepadFocusableCard(
                        shape = neonShape(16.dp),
                        interactionSource = optionInteractionSource,
                        addFocusTarget = false
                    ),
                    shape = neonChipShape(),
                    selected = selectedMask and value != 0,
                    onClick = { onToggle(value) },
                    interactionSource = optionInteractionSource,
                    colors = premiumFilterChipColors(),
                    label = { Text(label) }
                )
            }
        }
    }
}

@Composable
private fun ToggleRow(
    title: String,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
    helpText: String? = null,
    onResetToDefault: (() -> Unit)? = null
) {
    val interactionSource = remember { MutableInteractionSource() }
    val context = LocalContext.current
    val resetToast = stringResource(R.string.settings_reset_to_default_toast)
    val shape = neonShape(14.dp)
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .combinedClickable(
                interactionSource = interactionSource,
                indication = null,
                onClick = { onCheckedChange(!checked) },
                onLongClick = onResetToDefault?.let {
                    {
                        it()
                        Toast.makeText(context, resetToast, Toast.LENGTH_SHORT).show()
                    }
                }
            )
            .gamepadFocusableCard(
                shape = shape,
                interactionSource = interactionSource,
                addFocusTarget = false
            )
            .padding(horizontal = 10.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Row(
            modifier = Modifier.weight(1f),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Text(
                text = title,
                style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.SemiBold),
                modifier = Modifier.weight(1f, fill = false),
                color = MaterialTheme.colorScheme.onSurface
            )
            helpText?.let {
                SettingHelpButton(title = title, description = it)
            }
        }
        Switch(
            checked = checked,
            onCheckedChange = null
        )
    }
}

@Composable
private fun SliderRow(
    title: String,
    value: Float,
    valueLabel: String,
    range: ClosedFloatingPointRange<Float>,
    steps: Int,
    onValueChange: (Float) -> Unit,
    valueLabelForValue: ((Float) -> String)? = null,
    helpText: String? = null,
    onResetToDefault: (() -> Unit)? = null
) {
    var sliderValue by remember { mutableFloatStateOf(value) }
    val interactionSource = remember { MutableInteractionSource() }
    val context = LocalContext.current
    val resetToast = stringResource(R.string.settings_reset_to_default_toast)

    LaunchedEffect(value) {
        sliderValue = value
    }

    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .combinedClickable(
                    interactionSource = interactionSource,
                    indication = null,
                    onClick = {},
                    onLongClick = onResetToDefault?.let {
                        {
                            it()
                            Toast.makeText(context, resetToast, Toast.LENGTH_SHORT).show()
                        }
                    }
                ),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Row(
                modifier = Modifier.weight(1f),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                Text(
                    text = title,
                    style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.SemiBold),
                    modifier = Modifier.weight(1f, fill = false),
                    color = MaterialTheme.colorScheme.onSurface
                )
                helpText?.let {
                    SettingHelpButton(title = title, description = it)
                }
            }
            Text(
                text = valueLabelForValue?.invoke(sliderValue) ?: valueLabel,
                style = MaterialTheme.typography.labelLarge,
                color = MaterialTheme.colorScheme.primary
            )
        }
        SyncedSlider(
            value = sliderValue,
            onValueChange = {
                sliderValue = it
                onValueChange(it)
            },
            valueRange = range,
            steps = steps
        )
    }
}

@Composable
private fun PerGameKeyboardMouseSettingsSection(
    override: KeyboardMouseSettings?,
    globalSettings: KeyboardMouseSettings,
    onOverrideChange: (KeyboardMouseSettings?) -> Unit,
    consolePolicy: com.sbro.emucored.ui.common.ConsoleOverlayPolicy
) {
    val settings = override ?: globalSettings
    val policy = remember(consolePolicy) { KeyboardMouseConsolePolicy(consolePolicy) }
    val connection by KeyboardMouseManager.connection.collectAsState()
    var mappingSource by remember { mutableStateOf<KeyboardMouseMappingSource?>(null) }

    EditorSection(title = stringResource(R.string.settings_keyboard_mouse_section)) {
        ToggleRow(
            title = stringResource(R.string.settings_keyboard_input),
            checked = settings.keyboardEnabled,
            onCheckedChange = { onOverrideChange(settings.copy(keyboardEnabled = it)) },
            helpText = stringResource(R.string.settings_keyboard_input_desc)
        )
        if (settings.keyboardEnabled) {
            SelectionRow(
                title = stringResource(R.string.settings_keyboard_target_player),
                helpText = stringResource(R.string.legacy_help_keyboard_target),
                options = listOf(
                    0 to stringResource(R.string.settings_gamepad_player_1),
                    1 to stringResource(R.string.settings_gamepad_player_2)
                ),
                selectedValue = settings.keyboardTargetPad,
                onSelected = { onOverrideChange(settings.copy(keyboardTargetPad = it)) }
            )
            ManagerActionButton(
                icon = Icons.Rounded.Keyboard,
                title = stringResource(R.string.settings_keyboard_mapping_title),
                onClick = { mappingSource = KeyboardMouseMappingSource.KEYBOARD }
            )
        }
        ToggleRow(
            title = stringResource(R.string.settings_mouse_input),
            checked = settings.mouseEnabled,
            onCheckedChange = { onOverrideChange(settings.copy(mouseEnabled = it)) },
            helpText = stringResource(R.string.settings_mouse_input_desc)
        )
        if (settings.mouseEnabled) {
            SelectionRow(
                title = stringResource(R.string.settings_mouse_target_player),
                helpText = stringResource(R.string.legacy_help_mouse_target),
                options = listOf(
                    0 to stringResource(R.string.settings_gamepad_player_1),
                    1 to stringResource(R.string.settings_gamepad_player_2)
                ),
                selectedValue = settings.mouseTargetPad,
                onSelected = { onOverrideChange(settings.copy(mouseTargetPad = it)) }
            )
            ManagerActionButton(
                icon = Icons.Rounded.Mouse,
                title = stringResource(R.string.settings_mouse_mapping_title),
                onClick = { mappingSource = KeyboardMouseMappingSource.MOUSE }
            )
            ToggleRow(
                title = stringResource(R.string.settings_mouse_capture),
                checked = settings.mouseCaptureCursor,
                onCheckedChange = { onOverrideChange(settings.copy(mouseCaptureCursor = it)) },
                helpText = stringResource(R.string.settings_mouse_capture_desc)
            )
            ToggleRow(
                title = stringResource(R.string.settings_mouse_left_handed),
                checked = settings.mouseLeftHanded,
                onCheckedChange = { onOverrideChange(settings.copy(mouseLeftHanded = it)) },
                helpText = stringResource(R.string.settings_mouse_left_handed_desc)
            )
            SelectionRow(
                title = stringResource(R.string.settings_mouse_wheel),
                helpText = stringResource(R.string.legacy_help_mouse_wheel),
                options = listOf(
                    AppPreferences.MOUSE_WHEEL_OFF to stringResource(R.string.settings_mouse_wheel_off),
                    AppPreferences.MOUSE_WHEEL_DPAD to stringResource(R.string.settings_mouse_wheel_dpad),
                    AppPreferences.MOUSE_WHEEL_TRIGGERS to stringResource(R.string.settings_mouse_wheel_triggers),
                    AppPreferences.MOUSE_WHEEL_LEFT_STICK to stringResource(R.string.settings_mouse_wheel_left_stick),
                    AppPreferences.MOUSE_WHEEL_RIGHT_STICK to stringResource(R.string.settings_mouse_wheel_right_stick),
                    AppPreferences.MOUSE_WHEEL_SHOULDERS to stringResource(R.string.settings_mouse_wheel_shoulders)
                ).filter { policy.supportsWheel(it.first) },
                selectedValue = settings.mouseWheelMode.takeIf(policy::supportsWheel) ?: AppPreferences.MOUSE_WHEEL_OFF,
                onSelected = { onOverrideChange(settings.copy(mouseWheelMode = it)) }
            )
            if (settings.mouseWheelMode != AppPreferences.MOUSE_WHEEL_OFF && policy.supportsWheel(settings.mouseWheelMode)) {
                SliderRow(
                    title = stringResource(R.string.settings_mouse_wheel_pulse),
                    helpText = stringResource(R.string.legacy_help_mouse_wheel_pulse),
                    value = settings.mouseWheelPulseMs.toFloat(),
                    valueLabel = "${settings.mouseWheelPulseMs} ms",
                    range = AppPreferences.MOUSE_WHEEL_PULSE_MIN_MS.toFloat()..
                        AppPreferences.MOUSE_WHEEL_PULSE_MAX_MS.toFloat(),
                    steps = 0,
                    onValueChange = {
                        onOverrideChange(settings.copy(mouseWheelPulseMs = it.roundToInt()))
                    }
                )
            }
            SelectionRow(
                title = stringResource(R.string.settings_mouse_aim_mode),
                options = listOf(
                    AppPreferences.MOUSE_AIM_OFF to stringResource(R.string.settings_mouse_aim_off),
                    AppPreferences.MOUSE_AIM_RIGHT_STICK to stringResource(R.string.settings_mouse_aim_right_stick),
                    AppPreferences.MOUSE_AIM_LEFT_STICK to stringResource(R.string.settings_mouse_aim_left_stick)
                ).filter { policy.supportsAim(it.first) },
                selectedValue = settings.mouseAimMode.takeIf(policy::supportsAim) ?: AppPreferences.MOUSE_AIM_OFF,
                onSelected = { onOverrideChange(settings.copy(mouseAimMode = it)) },
                helpText = stringResource(R.string.settings_mouse_aim_mode_desc)
            )
            if (settings.mouseAimMode != KeyboardMouseBindings.MOUSE_AIM_OFF && policy.supportsAim(settings.mouseAimMode)) {
                SliderRow(
                    title = stringResource(R.string.settings_mouse_sensitivity),
                    helpText = stringResource(R.string.legacy_help_mouse_sensitivity),
                    value = settings.mouseSensitivity.toFloat(),
                    valueLabel = "${settings.mouseSensitivity}%",
                    range = AppPreferences.MOUSE_SENSITIVITY_MIN.toFloat()..
                        AppPreferences.MOUSE_SENSITIVITY_MAX.toFloat(),
                    steps = 0,
                    onValueChange = {
                        onOverrideChange(settings.copy(mouseSensitivity = it.roundToInt()))
                    }
                )
                SliderRow(
                    title = stringResource(R.string.settings_mouse_vertical_sensitivity),
                    helpText = stringResource(R.string.legacy_help_mouse_vertical_sensitivity),
                    value = settings.mouseVerticalSensitivity.toFloat(),
                    valueLabel = "${settings.mouseVerticalSensitivity}%",
                    range = AppPreferences.MOUSE_VERTICAL_SENSITIVITY_MIN.toFloat()..
                        AppPreferences.MOUSE_VERTICAL_SENSITIVITY_MAX.toFloat(),
                    steps = 0,
                    onValueChange = {
                        onOverrideChange(settings.copy(mouseVerticalSensitivity = it.roundToInt()))
                    }
                )
                SliderRow(
                    title = stringResource(R.string.settings_mouse_smoothing),
                    helpText = stringResource(R.string.legacy_help_mouse_smoothing),
                    value = settings.mouseSmoothing.toFloat(),
                    valueLabel = "${settings.mouseSmoothing}%",
                    range = AppPreferences.MOUSE_SMOOTHING_MIN.toFloat()..
                        AppPreferences.MOUSE_SMOOTHING_MAX.toFloat(),
                    steps = 0,
                    onValueChange = {
                        onOverrideChange(settings.copy(mouseSmoothing = it.roundToInt()))
                    }
                )
                SliderRow(
                    title = stringResource(R.string.settings_mouse_deadzone),
                    helpText = stringResource(R.string.legacy_help_mouse_deadzone),
                    value = settings.mouseAimDeadzone.toFloat(),
                    valueLabel = "${settings.mouseAimDeadzone}%",
                    range = AppPreferences.MOUSE_DEADZONE_MIN.toFloat()..
                        AppPreferences.MOUSE_DEADZONE_MAX.toFloat(),
                    steps = 0,
                    onValueChange = {
                        onOverrideChange(settings.copy(mouseAimDeadzone = it.roundToInt()))
                    }
                )
                ToggleRow(
                    title = stringResource(R.string.settings_mouse_invert_x),
                    checked = settings.mouseInvertX,
                    onCheckedChange = { onOverrideChange(settings.copy(mouseInvertX = it)) },
                    helpText = stringResource(R.string.settings_mouse_invert_x_desc)
                )
                ToggleRow(
                    title = stringResource(R.string.settings_mouse_invert_y),
                    checked = settings.mouseInvertY,
                    onCheckedChange = { onOverrideChange(settings.copy(mouseInvertY = it)) },
                    helpText = stringResource(R.string.settings_mouse_invert_y_desc)
                )
            }
        }
        if (settings.keyboardEnabled || settings.mouseEnabled) {
            Text(
                text = stringResource(R.string.settings_keyboard_mouse_game_desc),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                modifier = Modifier.padding(horizontal = 4.dp)
            )
        }
        if (connection.keyboardConnected) {
            Text(
                text = stringResource(R.string.settings_keyboard_connected),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                modifier = Modifier.padding(horizontal = 4.dp)
            )
        }
        if (connection.mouseConnected) {
            Text(
                text = stringResource(R.string.settings_mouse_connected),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                modifier = Modifier.padding(horizontal = 4.dp)
            )
        }
        ManagerActionButton(
            icon = Icons.Rounded.Restore,
            title = stringResource(R.string.settings_keyboard_mouse_mapping_reset_title),
            onClick = {
                onOverrideChange(
                    settings.copy(
                        keyboardBindingsByPad = settings.keyboardBindingsByPad - settings.keyboardTargetPad,
                        mouseBindingsByPad = settings.mouseBindingsByPad - settings.mouseTargetPad
                    )
                )
            }
        )
        if (override != null) {
            ManagerActionButton(
                icon = Icons.Rounded.Restore,
                title = stringResource(R.string.settings_keyboard_mouse_use_global),
                onClick = { onOverrideChange(null) }
            )
        }
    }

    mappingSource?.let { source ->
        KeyboardMouseMappingDialog(
            settings = settings,
            onSettingsChange = onOverrideChange,
            initialSource = source,
            onDismiss = { mappingSource = null },
            consolePolicy = consolePolicy
        )
    }
}

@Composable
@Suppress("unused")
private fun ManagerActionButton(
    modifier: Modifier = Modifier,
    icon: ImageVector,
    title: String,
    onClick: () -> Unit,
    destructive: Boolean = false
) {
    Surface(
        modifier = modifier,
        shape = neonShape(16.dp),
        color = if (destructive) {
            MaterialTheme.colorScheme.errorContainer.copy(alpha = 0.22f)
        } else {
            MaterialTheme.colorScheme.primary.copy(alpha = 0.08f)
        },
        border = BorderStroke(
            width = 1.dp,
            color = if (destructive) {
                MaterialTheme.colorScheme.error.copy(alpha = 0.12f)
            } else {
                MaterialTheme.colorScheme.primary.copy(alpha = 0.10f)
            }
        ),
        onClick = onClick
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 14.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Icon(
                imageVector = icon,
                contentDescription = null,
                tint = if (destructive) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.primary
            )
            Text(
                text = title,
                style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.SemiBold),
                color = if (destructive) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurface
            )
        }
    }
}

private fun Modifier.gameManagerFullBleed(): Modifier {
    return layout { measurable, constraints ->
        val sidePadding = ScreenHorizontalPadding.roundToPx()
        val expandedConstraints = constraints.copy(
            minWidth = (constraints.minWidth + sidePadding * 2).coerceAtLeast(0),
            maxWidth = (constraints.maxWidth + sidePadding * 2).coerceAtLeast(0)
        )
        val placeable = measurable.measure(expandedConstraints)
        layout(constraints.maxWidth, placeable.height) {
            placeable.placeRelative(-sidePadding, 0)
        }
    }
}

private fun Modifier.sectionContentFullBleed(horizontalPadding: Dp): Modifier {
    return layout { measurable, constraints ->
        val sidePadding = horizontalPadding.roundToPx()
        val expandedConstraints = constraints.copy(
            minWidth = (constraints.minWidth + sidePadding * 2).coerceAtLeast(0),
            maxWidth = (constraints.maxWidth + sidePadding * 2).coerceAtLeast(0)
        )
        val placeable = measurable.measure(expandedConstraints)
        layout(constraints.maxWidth, placeable.height) {
            placeable.placeRelative(-sidePadding, 0)
        }
    }
}

@Composable
private fun GameSettingsManagerTab.title(): String = when (this) {
    GameSettingsManagerTab.Core -> stringResource(R.string.settings_graphics_tab)
    GameSettingsManagerTab.Runtime -> stringResource(R.string.game_settings_manager_tab_system)
    GameSettingsManagerTab.Audio -> stringResource(R.string.settings_audio_tab)
    GameSettingsManagerTab.Controls -> stringResource(R.string.settings_controls_tab)
}

@Composable
private fun touchHapticsPresetOptions(): List<Pair<Int, String>> = listOf(
    AppPreferences.TOUCH_HAPTICS_PRESET_SOFT to stringResource(R.string.settings_touch_haptics_preset_soft),
    AppPreferences.TOUCH_HAPTICS_PRESET_BALANCED to stringResource(R.string.settings_touch_haptics_preset_balanced),
    AppPreferences.TOUCH_HAPTICS_PRESET_CRISP to stringResource(R.string.settings_touch_haptics_preset_crisp),
    AppPreferences.TOUCH_HAPTICS_PRESET_STRONG to stringResource(R.string.settings_touch_haptics_preset_strong)
)

@Composable
private fun gyroModeOptions(): List<Pair<Int, String>> = listOf(
    AppPreferences.GYRO_MODE_OFF to stringResource(R.string.settings_gyro_off),
    AppPreferences.GYRO_MODE_AIM to stringResource(R.string.settings_gyro_aim),
    AppPreferences.GYRO_MODE_STEERING to stringResource(R.string.settings_gyro_steering)
)

private fun SettingsSnapshot.toPerGameSettings(game: GameItem): PerGameSettings {
    return PerGameSettings(
        gameKey = game.path,
        gameTitle = game.title,
        gameSerial = game.serial,
        gamePlatform = game.platform,
        renderer = renderer,
        mediatekAngleOpenGl = mediatekAngleOpenGl,
        upscaleMultiplier = upscaleMultiplier,
        aspectRatio = aspectRatio,
        displayCrop = displayCrop,
        showFps = showFps,
        fpsOverlayMode = fpsOverlayMode,
        racingMode = racingMode,
        stickyButtons = stickyButtons,
        touchscreenLeftStick = touchscreenLeftStick,
        touchscreenLeftStickSensitivity = touchscreenLeftStickSensitivity,
        touchscreenRightStick = touchscreenRightStick,
        touchscreenRightStickSensitivity = touchscreenRightStickSensitivity,
        touchHaptics = touchHaptics,
        touchHapticsPreset = touchHapticsPreset,
        gyroMode = gyroMode,
        gyroSensitivity = gyroSensitivity,
        gyroSmoothing = gyroSmoothing,
        gyroInvertX = gyroInvertX,
        gyroInvertY = gyroInvertY,
        gamepadRightStickUpToR2 = gamepadRightStickUpToR2,
        gamepadRightStickDownToL2 = gamepadRightStickDownToL2,
        gamepadButtonHaptics = gamepadButtonHaptics,
        gamepadStickDeadzone = gamepadStickDeadzone,
        gamepadLeftStickSensitivity = gamepadLeftStickSensitivity,
        gamepadRightStickSensitivity = gamepadRightStickSensitivity,
        gamepadLeftStickNegativeDeadzone = gamepadLeftStickNegativeDeadzone,
        gamepadRightStickNegativeDeadzone = gamepadRightStickNegativeDeadzone,
        gamepadLeftStickAntiDeadzone = gamepadLeftStickAntiDeadzone,
        gamepadRightStickAntiDeadzone = gamepadRightStickAntiDeadzone,
        gamepadLeftStickCurve = gamepadLeftStickCurve,
        gamepadRightStickCurve = gamepadRightStickCurve,
        gamepadBindingsByPad = gamepadBindingsByPad,
        audioVolume = audioVolume,
        audioMuted = audioMuted,
        audioOutputLatencyMs = audioOutputLatencyMs,
        audioMinimalOutputLatency = audioMinimalOutputLatency,
        autoSaveOnExit = false,
        autoLoadOnStart = false,
        enableCheats = enableCheats,
        frameSkip = frameSkip,
        frameLimitEnabled = frameLimitEnabled,
        targetFps = targetFps
    )
}
