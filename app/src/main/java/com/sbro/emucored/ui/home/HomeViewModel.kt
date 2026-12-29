// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-2.0-or-later

package com.sbro.emucored.ui.home

import android.app.Activity
import android.app.Application
import android.net.Uri
import androidx.annotation.StringRes
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.SavedStateHandle
import androidx.lifecycle.viewModelScope
import com.sbro.emucored.core.keys.ConsoleKeyFiles
import com.sbro.emucored.R
import com.sbro.emucored.core.CiaInstallWorker
import com.sbro.emucored.core.CoreBinaryFingerprint
import com.sbro.emucored.core.gcwii.EcdGcWiiSessionEngine
import com.sbro.emucored.core.DeviceGpuInfoProvider
import com.sbro.emucored.core.DocumentPathResolver
import com.sbro.emucored.core.HardwareWarningPolicy
import com.sbro.emucored.core.EmuCoreNative
import com.sbro.emucored.core.EmulatorBridge
import com.sbro.emucored.core.N3dsGameFormats
import com.sbro.emucored.core.ProProductOffer
import com.sbro.emucored.core.ProPurchaseManager
import com.sbro.emucored.core.ProPurchaseTier
import com.sbro.emucored.core.SetupValidator
import com.sbro.emucored.core.StorageAccess
import com.sbro.emucored.data.AppPreferences
import com.sbro.emucored.data.HomeBackgroundRepository
import com.sbro.emucored.data.HomeBackgroundPreset
import com.sbro.emucored.data.HomeBackgroundType
import com.sbro.emucored.data.CoverArtRepository
import com.sbro.emucored.data.CoreMaintenanceRepository
import com.sbro.emucored.data.CoreUpdateResetAction
import com.sbro.emucored.data.CustomGameCoverRepository
import com.sbro.emucored.data.GameItem
import com.sbro.emucored.data.GamePlatform
import com.sbro.emucored.data.filterLibraryPlatforms
import com.sbro.emucored.data.resolveLibraryPlatforms
import com.sbro.emucored.data.toggleLibraryPlatform
import com.sbro.emucored.data.GameLibraryCacheRepository
import com.sbro.emucored.data.GameLibraryCacheSnapshot
import com.sbro.emucored.data.GameRepository
import com.sbro.emucored.data.RecentGameEntry
import com.sbro.emucored.data.decideCoreUpdateResetAction
import java.io.File
import java.util.Locale
import java.util.concurrent.atomic.AtomicBoolean
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.drop
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import androidx.core.net.toUri
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withPermit
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import java.text.Normalizer
import kotlin.time.Duration.Companion.milliseconds

private const val STARTUP_PATH_CHECK_ATTEMPTS = 4
private const val STARTUP_PATH_CHECK_DELAY_MS = 200L

enum class HomeSortOption {
    TITLE_ASC,
    TITLE_DESC,
    RECENT_DESC,
    RECENT_ASC,
    SIZE_DESC,
    SIZE_ASC,
    PLATFORM
}

enum class HomeLibraryViewMode {
    GRID, LIST, SHELF
}

data class HomeUiState(
    val games: List<GameItem> = emptyList(),
    val availablePlatforms: List<GamePlatform> = emptyList(),
    val platformFilter: Set<GamePlatform> = emptySet(),
    val recentGames: List<GameItem> = emptyList(),
    val isLoading: Boolean = true,
    val isRefreshing: Boolean = false,
    val isBootstrapping: Boolean = true,
    val gameFolderSet: Boolean = false,
    val setupComplete: Boolean = false,
    val showRecentGames: Boolean = true,
    val showHomeSearch: Boolean = false,
    val homeGridScale: Float = AppPreferences.DEFAULT_HOME_GRID_SCALE,
    val homeBackgroundType: HomeBackgroundType = HomeBackgroundType.NONE,
    val homeBackgroundPreset: HomeBackgroundPreset = HomeBackgroundPreset.OLYMPUS,
    val homeBackgroundRevision: Int = 0,
    val homeBackgroundDim: Int = AppPreferences.DEFAULT_HOME_BACKGROUND_DIM,
    val searchQuery: String = "",
    val sortOption: HomeSortOption = HomeSortOption.PLATFORM,
    val libraryViewMode: HomeLibraryViewMode = HomeLibraryViewMode.GRID,
    val lastStandardLibraryViewMode: HomeLibraryViewMode = HomeLibraryViewMode.GRID,
    val isCoverArtDisabled: Boolean = true,
    val showWelcomeDialog: Boolean = false,
    val showHardwareWarning: Boolean = false,
    val hardwareWarningGpu: String = "",
    val showCoreResetDialog: Boolean = false,
    val isProUnlocked: Boolean = false,
    val proPrice: String? = null,
    val proProducts: List<ProProductOffer> = emptyList(),
    val ownedProProductIds: Set<String> = emptySet(),
    val isProPurchaseStatusVerified: Boolean = false,
    val isProProductLoading: Boolean = false,
    val isProProductAvailable: Boolean = false,
    val isProPurchaseInProgress: Boolean = false,
    val proPurchaseMessageResId: Int? = null
)

private data class DeferredLibraryScan(
    val rootPaths: List<String>,
    val isInitialLoad: Boolean,
    val showRefreshIndicator: Boolean
)

/**
 * Tracks a CIA install started from the library: the package being installed,
 * the progress reported by the core, and the final [InstallStatus]-derived
 * outcome. A successful install also carries the NAND path of the installed
 * title so the UI can boot it right away.
 */
data class CiaInstallUiState(
    val game: GameItem? = null,
    val total: Int = 0,
    val current: Int = 0,
    val isFinished: Boolean = false,
    val success: Boolean = false,
    @StringRes val messageResId: Int? = null,
    val installedLaunchPath: String? = null,
    val launchedFromNativeUi: Boolean = false
)

class HomeViewModel(application: Application, private val savedStateHandle: SavedStateHandle) : AndroidViewModel(application) {

    companion object {
        private const val AUTO_REFRESH_INTERVAL_MS = 15 * 60 * 1000L
    }

    /** Folders the user added that the app can no longer open: access was taken away or the card is out. */
    private val _lostGameFolders = MutableStateFlow<List<String>>(emptyList())
    val lostGameFolders: StateFlow<List<String>> = _lostGameFolders.asStateFlow()
    private val gameFolderRecheck = MutableStateFlow(0)

    private val repository = GameRepository()
    private val libraryCacheRepository = GameLibraryCacheRepository(application)
    private val customGameCoverRepository = CustomGameCoverRepository(application)
    private val preferences = AppPreferences(application)
    private val homeBackgroundRepository = HomeBackgroundRepository(application)
    private val proPurchaseManager = ProPurchaseManager.getInstance(application)
    @Volatile private var allGames: List<GameItem> = emptyList()
    private var recentEntries: List<RecentGameEntry> = emptyList()
    private var coverSyncJob: Job? = null
    private var searchJob: Job? = null
    private var libraryInitialized = false
    private var libraryPlatformFilterTouched = false
    private var currentLibraryRoot: String? = null
    private var currentLibraryPaths: List<String> = emptyList()
    private var preferEnglishGameTitles = false
    private var titlesPreferenceInitialized = false
    private var coverArtStyleInitialized = false
    private var coverBaseUrlInitialized = false
    private var coverCacheRevisionInitialized = false
    private var customCoversRevisionInitialized = false
    private var currentCoverArtStyle = AppPreferences.COVER_ART_STYLE_3D
    private var currentCoverDownloadBaseUrl: String? = null
    private var coverThemeDark: Boolean? = null
    private val scanMutex = Mutex()
    private var deferredLibraryScan: DeferredLibraryScan? = null
    private var deferredWorkJob: Job? = null
    private var deferredCoverSync = false
    private var pendingCoreFingerprint: String? = null
    private val publishPending = AtomicBoolean(false)
    private var gcWiiPrepared = false
    private var publishJob: Job? = null

    private val _uiState = MutableStateFlow(HomeUiState(platformFilter = restoreLibraryPlatforms(savedStateHandle)))
    val uiState: StateFlow<HomeUiState> = _uiState.asStateFlow()

    private val _ciaInstallState = MutableStateFlow(CiaInstallUiState())
    val ciaInstallState: StateFlow<CiaInstallUiState> = _ciaInstallState.asStateFlow()
    private var ciaInstallJob: Job? = null

    init {
        // Capture this before starting the SavedStateHandle writer below; otherwise
        // its initial empty emission can hide the selection persisted in DataStore.
        val hasSessionSelection =
            savedStateHandle.contains(LIBRARY_PLATFORMS_STATE_KEY) ||
                savedStateHandle.contains(LIBRARY_PLATFORM_STATE_KEY)
        viewModelScope.launch { ConsoleKeyFiles.changes.drop(1).collect { refreshGames() } }
        viewModelScope.persistLibraryPlatforms(_uiState.map { it.platformFilter }, savedStateHandle)
        viewModelScope.launch {
            if (!hasSessionSelection && !libraryPlatformFilterTouched) {
                val stored = runCatching { preferences.libraryPlatformFilters.first() }
                    .getOrDefault(emptySet())
                if (stored.isNotEmpty() && !libraryPlatformFilterTouched) {
                    _uiState.update { it.copy(platformFilter = stored) }
                    publishVisibleGames()
                }
            }
            // Persist after loading so the initial empty state cannot overwrite
            // the user's platform selection on a fresh app start.
            _uiState.map { it.platformFilter }.distinctUntilChanged().collect { selected ->
                preferences.setLibraryPlatformFilters(selected)
            }
        }
        viewModelScope.launch {
            preferences.homeGridScale.collect { scale ->
                _uiState.update { it.copy(homeGridScale = scale) }
            }
        }
        viewModelScope.launch {
            preferences.homeBackgroundType.collect { type ->
                val availableType = if (
                    type == HomeBackgroundType.BUILT_IN ||
                    homeBackgroundRepository.existingFile(type) != null
                ) {
                    type
                } else {
                    HomeBackgroundType.NONE
                }
                _uiState.update { it.copy(homeBackgroundType = availableType) }
            }
        }
        viewModelScope.launch {
            preferences.homeBackgroundPreset.collect { preset ->
                _uiState.update { it.copy(homeBackgroundPreset = preset) }
            }
        }
        viewModelScope.launch {
            preferences.homeBackgroundRevision.collect { revision ->
                _uiState.update { it.copy(homeBackgroundRevision = revision) }
            }
        }
        viewModelScope.launch {
            preferences.homeBackgroundDim.collect { dim ->
                _uiState.update { it.copy(homeBackgroundDim = dim) }
            }
        }
        viewModelScope.launch {
            preferences.welcomeDialogShown.distinctUntilChanged().collect { shown ->
                _uiState.update { it.copy(showWelcomeDialog = !shown) }
            }
        }
        viewModelScope.launch {
            combine(
                preferences.hardwareWarningShown.distinctUntilChanged(),
                DeviceGpuInfoProvider.snapshot
            ) { shown, snapshot -> shown to snapshot }
                .collect { (shown, snapshot) ->
                    val resolved = snapshot ?: return@collect
                    val shouldShow = HardwareWarningPolicy.shouldShow(resolved.tier, shown)
                    _uiState.update { it.copy(
                        showHardwareWarning = shouldShow,
                        hardwareWarningGpu = resolved.model?.displayName.orEmpty()
                    ) }
                }
        }
        viewModelScope.launch {
            val context = getApplication<Application>()
            val currentFingerprint = withContext(Dispatchers.IO) {
                CoreBinaryFingerprint.current(context)
            }
            pendingCoreFingerprint = currentFingerprint
            val storedFingerprint = preferences.lastCoreBinaryFingerprint.first()
            val hadExistingInstall = preferences.welcomeDialogShown.first()
            when (decideCoreUpdateResetAction(storedFingerprint, currentFingerprint, hadExistingInstall)) {
                CoreUpdateResetAction.STORE_SILENTLY ->
                    preferences.setLastCoreBinaryFingerprint(currentFingerprint)
                CoreUpdateResetAction.PROMPT ->
                    _uiState.update { it.copy(showCoreResetDialog = true) }
                CoreUpdateResetAction.NONE -> Unit
            }
        }
        viewModelScope.launch {
            proPurchaseManager.state.collect { proState ->
                _uiState.update { it.copy(
                    isProUnlocked = proState.isProUnlocked,
                    proPrice = proState.productPrice,
                    proProducts = proState.products,
                    ownedProProductIds = proState.ownedProductIds,
                    isProPurchaseStatusVerified = proState.isPurchaseStatusVerified,
                    isProProductLoading = proState.isProductLoading,
                    isProProductAvailable = proState.isProductAvailable,
                    isProPurchaseInProgress = proState.isPurchaseInProgress,
                    proPurchaseMessageResId = proState.messageResId
                ) }
            }
        }
        viewModelScope.launch {
            // Choosing a lost folder again does not change its path, so the check has its own trigger.
            combine(preferences.gamePaths.distinctUntilChanged(), gameFolderRecheck) { paths, _ -> paths }.collect { paths ->
                val folders = checkGameFolders(paths, STARTUP_PATH_CHECK_ATTEMPTS)
                _lostGameFolders.value = folders.lost
                val effectivePaths = folders.open
                val libraryKey = libraryKey(effectivePaths)
                if (currentLibraryRoot != libraryKey) {
                    allGames = emptyList()
                }
                currentLibraryPaths = effectivePaths
                currentLibraryRoot = libraryKey
                if (effectivePaths.isNotEmpty()) {
                    val cacheSnapshot = resolveCacheSnapshot(libraryKey)
                    val hasCachedGames = cacheSnapshot.games.isNotEmpty()
                    if (hasCachedGames) {
                        allGames = cacheSnapshot.games
                        currentLibraryRoot = libraryKey
                        libraryInitialized = true
                        _uiState.update { it.copy(
                            gameFolderSet = true,
                            isLoading = false,
                            isRefreshing = false
                        ) }
                        publishVisibleGames()
                        updateBootstrapState()
                    } else {
                        libraryInitialized = false
                        updateBootstrapState()
                        _uiState.update { it.copy(
                            gameFolderSet = true,
                            isLoading = true,
                            isRefreshing = false
                        ) }
                    }
                    requestLibraryScan(effectivePaths, isInitialLoad = true)
                } else {
                    allGames = emptyList()
                    currentLibraryRoot = null
                    currentLibraryPaths = emptyList()
                    libraryInitialized = true
                    _uiState.update { it.copy(
                        gameFolderSet = false,
                        isLoading = false,
                        isRefreshing = false
                    ) }
                    publishVisibleGames()
                    updateBootstrapState()
                }
            }
        }
        viewModelScope.launch {
            preferences.onboardingCompleted.distinctUntilChanged().collect { completed ->
                _uiState.update { it.copy(setupComplete = completed) }
            }
        }
        viewModelScope.launch {
            preferences.preferEnglishGameTitles.distinctUntilChanged().collect { enabled ->
                val shouldRefreshLibrary = titlesPreferenceInitialized && preferEnglishGameTitles != enabled
                preferEnglishGameTitles = enabled
                titlesPreferenceInitialized = true
                if (!shouldRefreshLibrary) return@collect
                if (currentLibraryPaths.isEmpty()) return@collect
                allGames = emptyList()
                requestLibraryScan(currentLibraryPaths)
            }
        }
        viewModelScope.launch {
            preferences.recentGames.distinctUntilChanged().collect { entries ->
                recentEntries = entries
                publishVisibleGames()
            }
        }
        viewModelScope.launch {
            preferences.showRecentGames.distinctUntilChanged().collect { enabled ->
                _uiState.update { it.copy(showRecentGames = enabled) }
                publishVisibleGames()
            }
        }
        viewModelScope.launch {
            preferences.showHomeSearch.distinctUntilChanged().collect { enabled ->
                _uiState.update { it.copy(showHomeSearch = enabled) }
            }
        }
        viewModelScope.launch {
            preferences.homeLibraryViewMode.distinctUntilChanged().collect { mode ->
                val resolvedMode = when (mode) {
                    1 -> HomeLibraryViewMode.LIST
                    2 -> HomeLibraryViewMode.SHELF
                    else -> HomeLibraryViewMode.GRID
                }
                val lastStandardMode = when (resolvedMode) {
                    HomeLibraryViewMode.SHELF -> _uiState.value.lastStandardLibraryViewMode
                    else -> resolvedMode
                }
                _uiState.update { it.copy(
                    libraryViewMode = resolvedMode,
                    lastStandardLibraryViewMode = lastStandardMode
                ) }
            }
        }
        viewModelScope.launch {
            preferences.coverArtStyle.distinctUntilChanged().collect { style ->
                _uiState.update { it.copy(
                    isCoverArtDisabled = style == AppPreferences.COVER_ART_STYLE_DISABLED
                ) }
                val shouldRefreshLibrary = coverArtStyleInitialized && currentCoverArtStyle != style
                currentCoverArtStyle = style
                coverArtStyleInitialized = true
                if (shouldRefreshLibrary) {
                    handleCoverSourceChanged()
                }
            }
        }
        viewModelScope.launch {
            preferences.coverDownloadBaseUrl.distinctUntilChanged().collect { baseUrl ->
                val shouldRefreshLibrary = coverBaseUrlInitialized && currentCoverDownloadBaseUrl != baseUrl
                currentCoverDownloadBaseUrl = baseUrl
                coverBaseUrlInitialized = true
                if (shouldRefreshLibrary) {
                    handleCoverSourceChanged()
                }
            }
        }
        viewModelScope.launch {
            preferences.coverCacheRevision.collect {
                if (coverCacheRevisionInitialized) {
                    handleCoverCacheCleared()
                } else {
                    coverCacheRevisionInitialized = true
                }
            }
        }
        viewModelScope.launch {
            preferences.customCoversRevision.collect {
                if (customCoversRevisionInitialized) handleCustomCoversReset()
                else customCoversRevisionInitialized = true
            }
        }
    }

    fun clearRecentGames() {
        viewModelScope.launch { preferences.clearRecentGames() }
    }

    fun onFolderSelected(uri: Uri) {
        val context = getApplication<Application>()
        viewModelScope.launch(Dispatchers.IO) {
            StorageAccess.takeGameFolderPermission(context, uri)
            preferences.addGamePath(uri.toString())
            recheckGameFolders()
        }
    }

    /** Coming back to the library: a card may have been inserted or access may have changed meanwhile. */
    fun recheckGameFolders() {
        viewModelScope.launch {
            if (!libraryInitialized) return@launch
            val folders = checkGameFolders(preferences.gamePaths.first(), attempts = 1)
            if (folders.differsFrom(currentLibraryPaths)) {
                gameFolderRecheck.update { it + 1 }
            } else if (allGames.isEmpty() && folders.open.isNotEmpty() && !_uiState.value.isRefreshing) {
                // The folder was empty before: games may have been copied into it meanwhile.
                requestLibraryScan(folders.open)
            }
        }
    }

    fun removeLostGameFolder(path: String) {
        viewModelScope.launch(Dispatchers.IO) {
            preferences.removeGamePath(path)
            StorageAccess.releasePersistedPermission(getApplication(), path)
        }
    }

    fun refreshGames() {
        viewModelScope.launch {
            if (_uiState.value.isLoading || _uiState.value.isRefreshing) return@launch
            val paths = preferences.gamePaths.first()
            if (paths.isEmpty()) return@launch
            val folders = checkGameFolders(paths, attempts = 1)
            if (folders.differsFrom(currentLibraryPaths)) {
                gameFolderRecheck.update { it + 1 }
            } else {
                requestLibraryScan(folders.open, showRefreshIndicator = true)
            }
        }
    }

    /**
     * Looks up the NAND copy of an installed title whose id matches [game]'s
     * CIA image. Returns null when the image has not been installed (yet).
     */
    suspend fun findInstalledCiaPath(game: GameItem): String? = withContext(Dispatchers.IO) {
        val context = getApplication<Application>()
        if (!EmuCoreNative.isLoaded) return@withContext null
        val ciaPath = runCatching {
            DocumentPathResolver.prepareGameLaunchPath(context, game.path)
        }.getOrNull() ?: return@withContext null
        val ciaTitleId = runCatching {
            if (N3dsGameFormats.isCiaFile(game.fileName)) {
                EmuCoreNative.getCiaTitleId(ciaPath)
            } else {
                EmuCoreNative.getTitleId(ciaPath)
            }
        }.getOrNull() ?: 0L
        if (ciaTitleId == 0L) return@withContext null

        runCatching { EmuCoreNative.getInstalledGamePathsImpl() }.getOrNull()
            ?.mapNotNull { entry -> entry?.substringBeforeLast('|') }
            ?.firstOrNull { installedPath ->
                runCatching { EmuCoreNative.getTitleId(installedPath) }
                    .getOrNull() == ciaTitleId
            }
            // The core reports user-directory-relative paths with a leading
            // slash (for example "/sdmc/Nintendo 3DS/.../00000000.app"); turn
            // them into absolute paths so the metadata reader and cover lookup
            // can open them.
            ?.let { installedPath ->
                val candidate = File(installedPath)
                val relative = installedPath.trimStart('/')
                if (candidate.isAbsolute && candidate.exists()) {
                    installedPath
                } else {
                    File(com.sbro.emucored.core.CoreFolders.n3ds(context.filesDir), relative).absolutePath
                }
            }
    }

    /**
     * Installs [game]'s CIA image into the emulated NAND through the core's
     * install bridge. Progress is surfaced through [ciaInstallState]; when the
     * install succeeds the resulting NAND path is included so the UI can boot
     * the title without a second scan.
     */
    fun installCia(game: GameItem, launchedFromNativeUi: Boolean = false) {
        if (ciaInstallJob?.isActive == true) return
        ciaInstallJob = viewModelScope.launch {
            val context = getApplication<Application>()
            _ciaInstallState.value = CiaInstallUiState(game = game, launchedFromNativeUi = launchedFromNativeUi)

            val status = withContext(Dispatchers.IO) {
                val ciaPath = runCatching {
                    DocumentPathResolver.prepareGameLaunchPath(context, game.path)
                }.getOrNull() ?: return@withContext null

                val worker = CiaInstallWorker()
                worker.setOnProgressListener { total, current ->
                    _ciaInstallState.value = _ciaInstallState.value.copy(
                        total = total,
                        current = current
                    )
                }
                runCatching { worker.install(ciaPath) }.getOrNull()
            }

            val success = status == EmuCoreNative.InstallStatus.Success
            var installedLaunchPath: String? = null
            if (success) {
                installedLaunchPath = findInstalledCiaPath(game)
                refreshGames()
            }
            _ciaInstallState.value = _ciaInstallState.value.copy(
                isFinished = true,
                success = success,
                installedLaunchPath = installedLaunchPath,
                messageResId = when (status) {
                    EmuCoreNative.InstallStatus.Success -> R.string.cia_install_success
                    EmuCoreNative.InstallStatus.ErrorEncrypted -> R.string.cia_install_error_encrypted
                    EmuCoreNative.InstallStatus.ErrorInvalid -> R.string.cia_install_error_invalid
                    EmuCoreNative.InstallStatus.ErrorAborted,
                    EmuCoreNative.InstallStatus.Cancelled -> R.string.cia_install_cancelled
                    EmuCoreNative.InstallStatus.ErrorFileNotFound,
                    EmuCoreNative.InstallStatus.ErrorFailedToOpenFile -> R.string.cia_install_error_not_found
                    null -> R.string.cia_install_error_not_found
                }
            )
        }
    }

    /** Clears the install dialog state once the user acknowledged the result. */
    fun dismissCiaInstall() {
        if (ciaInstallJob?.isActive == true) return
        _ciaInstallState.value = CiaInstallUiState()
    }

    suspend fun setCustomCover(game: GameItem, sourceUri: Uri): Boolean = withContext(Dispatchers.IO) {
        scanMutex.withLock {
            val customCoverPath = customGameCoverRepository.saveCustomCover(game.path, sourceUri)
                ?: return@withLock false
            synchronized(this@HomeViewModel) {
                // Reset may have removed the file after its save completed.
                if (customGameCoverRepository.findCustomCoverPath(game.path) != customCoverPath)
                    return@withLock false
                allGames = allGames.map { current ->
                    if (current.path == game.path) current.copy(coverArtPath = customCoverPath) else current
                }
            }
            publishVisibleGames()
            currentLibraryRoot?.let { libraryCacheRepository.save(it, allGames, preferEnglishGameTitles) }
            true
        }
    }

    suspend fun resetCustomCover(game: GameItem): Boolean = withContext(Dispatchers.IO) {
        val result = customGameCoverRepository.removeCustomCover(game.path)
        preferences.notifyCustomCoversReset()
        result
    }

    private suspend fun handleCustomCoversReset() = withContext(Dispatchers.IO) {
        scanMutex.withLock {
            coverSyncJob?.cancel()
            val context = getApplication<Application>()
            val replacements = allGames.filter { customGameCoverRepository.isCustomCoverPath(it.coverArtPath) }
                .associate { game ->
                    game.path to (game.coverArtPath to repository.findCoverForGame(
                        game.path,
                        context,
                        game.serial,
                        game.title
                    ))
                }
            synchronized(this@HomeViewModel) {
                allGames = allGames.map { game ->
                    val replacement = replacements[game.path]
                    if (replacement != null && game.coverArtPath == replacement.first &&
                        customGameCoverRepository.findCustomCoverPath(game.path) == null) {
                        game.copy(coverArtPath = replacement.second)
                    } else game
                }
            }
            publishVisibleGames()
            currentLibraryRoot?.let { libraryCacheRepository.save(it, allGames, preferEnglishGameTitles) }
            syncMissingCovers()
        }
    }

    fun updateSearchQuery(query: String) {
        _uiState.update { it.copy(searchQuery = query) }
        searchJob?.cancel()
        searchJob = viewModelScope.launch {
            delay(180.milliseconds)
            publishVisibleGames()
        }
    }

    fun updatePlatformFilter(platform: GamePlatform?) {
        libraryPlatformFilterTouched = true
        val selection = resolveLibraryPlatforms(allGames, toggleLibraryPlatform(_uiState.value.platformFilter, platform), libraryInitialized)
        _uiState.update { it.copy(platformFilter = selection.selected) }
        publishVisibleGames()
    }

    fun updateSortOption(option: HomeSortOption) {
        _uiState.update { it.copy(sortOption = option) }
        publishVisibleGames()
    }

    fun toggleLibraryViewMode() {
        viewModelScope.launch {
            val state = _uiState.value
            val targetMode = when (state.libraryViewMode) {
                HomeLibraryViewMode.GRID -> HomeLibraryViewMode.LIST
                HomeLibraryViewMode.LIST -> HomeLibraryViewMode.GRID
                HomeLibraryViewMode.SHELF -> state.lastStandardLibraryViewMode
            }
            preferences.setHomeLibraryViewMode(targetMode.toPreferenceValue())
        }
    }

    fun toggleShelfMode() {
        viewModelScope.launch {
            val state = _uiState.value
            val targetMode = if (state.libraryViewMode == HomeLibraryViewMode.SHELF) {
                state.lastStandardLibraryViewMode
            } else {
                HomeLibraryViewMode.SHELF
            }
            preferences.setHomeLibraryViewMode(targetMode.toPreferenceValue())
        }
    }

    fun enable3dCoverArt() {
        viewModelScope.launch {
            preferences.setCoverArtStyle(AppPreferences.COVER_ART_STYLE_3D)
        }
    }

    private fun scanGames(
        paths: List<String>,
        isInitialLoad: Boolean = false,
        showRefreshIndicator: Boolean = false
    ) {
        val rootPath = libraryKey(paths)
        viewModelScope.launch(Dispatchers.IO) {
            scanMutex.withLock {
                try {
                    if (shouldDeferLibraryWork(paths, isInitialLoad, showRefreshIndicator)) return@withLock
                    val cacheSnapshot = resolveCacheSnapshot(rootPath)
                    val cachedGames = cacheSnapshot.games
                    val showFullScreenLoader = false
                    _uiState.update { it.copy(
                        isLoading = showFullScreenLoader,
                        isRefreshing = showRefreshIndicator && !showFullScreenLoader
                    ) }
                    publishCachedGamesIfAvailable(rootPath, cachedGames)
                    if (shouldSkipAutoRescan(isInitialLoad, cacheSnapshot)) {
                        libraryInitialized = true
                        _uiState.update { it.copy(
                            isLoading = false,
                            isRefreshing = false
                        ) }
                        updateBootstrapState()
                        syncMissingCovers()
                        return@withLock
                    }
                    val context = getApplication<Application>()
                    val cachedByPath = cachedGames.associateBy { it.path }
                    val scannedGames = paths.flatMap { path ->
                        if (path.startsWith("content://")) {
                            repository.scanDirectoryFromUri(
                                path.toUri(), context, cachedByPath,
                                shouldAbort = { EmulatorBridge.isVmActive() },
                                preferEnglishTitles = preferEnglishGameTitles
                            )
                        } else {
                            repository.scanDirectory(
                                path, context, cachedByPath,
                                shouldAbort = { EmulatorBridge.isVmActive() },
                                preferEnglishTitles = preferEnglishGameTitles
                            )
                        }
                    }.distinctBy { GameRepository.libraryIdentity(it.path) }
                        .sortedBy { it.title.lowercase() }
                    if (EmulatorBridge.isVmActive()) {
                        queueDeferredLibraryWork(
                            rootPaths = paths,
                            isInitialLoad = false,
                            showRefreshIndicator = showRefreshIndicator
                        )
                        _uiState.update { it.copy(
                            isLoading = false,
                            isRefreshing = false
                        ) }
                        return@withLock
                    }
                    allGames = scannedGames
                    currentLibraryRoot = rootPath
                    currentLibraryPaths = paths
                    libraryInitialized = true
                    _uiState.update { it.copy(
                        isLoading = false,
                        isRefreshing = false
                    ) }
                    publishVisibleGames()
                    updateBootstrapState()
                    libraryCacheRepository.save(rootPath, allGames, preferEnglishGameTitles)
                    syncMissingCovers()
                } catch (_: Exception) {
                    // A game that starts stops the scan; what was not read yet is read after the game.
                    if (EmulatorBridge.isVmActive()) {
                        queueDeferredLibraryWork(paths, isInitialLoad = false, showRefreshIndicator = showRefreshIndicator)
                    }
                    completeLibraryScanWithFallback(rootPath)
                }
            }
        }
    }

    private fun completeLibraryScanWithFallback(rootPath: String) {
        currentLibraryRoot = rootPath
        libraryInitialized = true
        _uiState.update { it.copy(
            isLoading = false,
            isRefreshing = false
        ) }
        publishVisibleGames()
        updateBootstrapState()
    }

    private fun requestLibraryScan(
        rootPaths: List<String>,
        isInitialLoad: Boolean = false,
        showRefreshIndicator: Boolean = false
    ) {
        val normalized = rootPaths.map(String::trim).filter(String::isNotBlank).distinct()
        if (normalized.isEmpty()) return
        if (shouldDeferLibraryWork(normalized, isInitialLoad, showRefreshIndicator)) return
        scanGames(normalized, isInitialLoad, showRefreshIndicator)
    }

    private fun shouldDeferLibraryWork(
        rootPaths: List<String>,
        isInitialLoad: Boolean,
        showRefreshIndicator: Boolean
    ): Boolean {
        if (!EmulatorBridge.isVmActive()) return false
        val rootPath = libraryKey(rootPaths)
        val cacheSnapshot = resolveCacheSnapshot(rootPath)
        publishCachedGamesIfAvailable(rootPath, cacheSnapshot.games)
        queueDeferredLibraryWork(rootPaths, isInitialLoad, showRefreshIndicator)
        _uiState.update { it.copy(
            isLoading = false,
            isRefreshing = false
        ) }
        updateBootstrapState()
        return true
    }

    private fun queueDeferredLibraryWork(
        rootPaths: List<String>,
        isInitialLoad: Boolean,
        showRefreshIndicator: Boolean
    ) {
        val existing = deferredLibraryScan
        deferredLibraryScan = DeferredLibraryScan(
            rootPaths = rootPaths,
            isInitialLoad = isInitialLoad || existing?.isInitialLoad == true,
            showRefreshIndicator = showRefreshIndicator || existing?.showRefreshIndicator == true
        )
        startDeferredWorkMonitor()
    }

    private fun startDeferredWorkMonitor() {
        if (deferredWorkJob?.isActive == true) return
        deferredWorkJob = viewModelScope.launch {
            try {
                while (true) {
                    if (EmulatorBridge.isVmActive()) {
                        delay(1500.milliseconds)
                        continue
                    }

                    val pendingScan = deferredLibraryScan
                    if (pendingScan != null) {
                        deferredLibraryScan = null
                        requestLibraryScan(
                            rootPaths = pendingScan.rootPaths,
                            isInitialLoad = pendingScan.isInitialLoad,
                            showRefreshIndicator = pendingScan.showRefreshIndicator
                        )
                        return@launch
                    }

                    if (deferredCoverSync) {
                        deferredCoverSync = false
                        syncMissingCovers()
                        return@launch
                    }

                    return@launch
                }
            } finally {
                deferredWorkJob = null
                if (!EmulatorBridge.isVmActive() && (deferredLibraryScan != null || deferredCoverSync)) {
                    startDeferredWorkMonitor()
                }
            }
        }
    }

    private fun resolveCacheSnapshot(rootPath: String): GameLibraryCacheSnapshot {
        val inMemoryGames = allGames.takeIf { currentLibraryRoot == rootPath && it.isNotEmpty() }
        return if (inMemoryGames != null) {
            GameLibraryCacheSnapshot(inMemoryGames, System.currentTimeMillis())
        } else {
            libraryCacheRepository.loadSnapshot(rootPath, preferEnglishGameTitles)
        }
    }

    private fun libraryKey(paths: List<String>): String =
        GameLibraryCacheRepository.libraryKey(paths)

    private fun shouldSkipAutoRescan(isInitialLoad: Boolean, cacheSnapshot: GameLibraryCacheSnapshot): Boolean {
        if (!isInitialLoad) return false
        if (cacheSnapshot.games.isEmpty()) return false
        val coverRepository = CoverArtRepository(getApplication())
        if (currentCoverArtStyle != AppPreferences.COVER_ART_STYLE_DISABLED &&
            cacheSnapshot.games.any {
                it.serial.isNullOrBlank() || it.coverArtPath.isNullOrBlank() ||
                    coverRepository.isMissingManagedCover(it.coverArtPath) ||
                    customGameCoverRepository.isMissingCustomCover(it.coverArtPath)
            }
        ) {
            return false
        }
        val cacheAge = System.currentTimeMillis() - cacheSnapshot.savedAt
        return cacheAge in 0 until AUTO_REFRESH_INTERVAL_MS
    }

    private fun publishCachedGamesIfAvailable(rootPath: String, cachedGames: List<GameItem>) {
        if (cachedGames.isEmpty()) return
        if (currentLibraryRoot == rootPath && allGames.isNotEmpty()) return
        allGames = cachedGames
        currentLibraryRoot = rootPath
        libraryInitialized = true
        publishVisibleGames()
        updateBootstrapState()
    }

    /** The 3000 system files of the GameCube and Wii core are unpacked while the library is on screen, not when a game starts. */
    private fun prepareGcWii() {
        if (gcWiiPrepared || allGames.none { it.platform == GamePlatform.GAMECUBE || it.platform == GamePlatform.WII }) return
        gcWiiPrepared = true
        viewModelScope.launch(Dispatchers.IO) {
            delay(2000.milliseconds)
            val _ = runCatching { EcdGcWiiSessionEngine.prepareSystemData(getApplication()) }
        }
    }

    /**
     * Recomputes the visible game list off the main thread. Callers only
     * request a refresh; concurrent requests collapse into a single pass so
     * a cover sync does not trigger one full catalog lookup per finished
     * download. A cheap synchronous pass runs first so the library never
     * flashes an empty state while the cover pass resolves in the background.
     */
    private fun publishVisibleGames() {
        publishVisibleGamesNow()
        prepareGcWii()
        if (!publishPending.compareAndSet(false, true)) return
        if (publishJob?.isActive == true) return
        publishJob = viewModelScope.launch(Dispatchers.Default) {
            do {
                publishPending.set(false)
                val state = _uiState.value
                val (games, recent) = resolveVisibleGames(state)
                _uiState.update { current ->
                    if (current.platformFilter == state.platformFilter &&
                        current.searchQuery == state.searchQuery && current.sortOption == state.sortOption &&
                        current.showRecentGames == state.showRecentGames
                    ) current.copy(games = games, recentGames = recent) else current.also { publishPending.set(true) }
                }
            } while (publishPending.get())
        }
    }

    private fun publishVisibleGamesNow() {
        val snapshot = synchronized(this) { allGames }
        _uiState.update { current ->
            val selection = resolveLibraryPlatforms(snapshot, current.platformFilter, libraryInitialized)
            val state = current.copy(availablePlatforms = selection.available, platformFilter = selection.selected)
            val (games, recent) = filterAndSortGames(snapshot, state)
            state.copy(games = games, recentGames = recent)
        }
    }

    private fun resolveVisibleGames(state: HomeUiState): Pair<List<GameItem>, List<GameItem>> {
        val covers = CoverArtRepository(getApplication())
        val snapshot: List<GameItem>
        synchronized(this) {
            allGames = allGames.map { game ->
                val selected = covers.displayCoverPath(
                    game.serial,
                    game.coverLookupTitle,
                    game.coverArtPath,
                    game.platform,
                    game.coverLookupTitles.drop(1)
                )
                if (selected == game.coverArtPath) game else game.copy(coverArtPath = selected)
            }
            snapshot = allGames
        }
        return filterAndSortGames(snapshot, state)
    }

    private fun filterAndSortGames(
        snapshot: List<GameItem>,
        state: HomeUiState
    ): Pair<List<GameItem>, List<GameItem>> {
        val query = normalizeSearchToken(state.searchQuery)
        val filtered = snapshot.filterLibraryPlatforms(state.platformFilter).filter { game ->
            query.isBlank() ||
                normalizeSearchToken(game.title).contains(query) ||
                normalizeSearchToken(game.fileName).contains(query) ||
                normalizeSearchToken(game.serial).contains(query)
        }
        // Each title is normalized once up front: a comparator that normalizes on every comparison redid it
        // n log n times on each keystroke of a search.
        val tokens = java.util.IdentityHashMap<GameItem, Array<String>>(filtered.size)
        filtered.forEach { tokens[it] = arrayOf(normalizeSortToken(it.title), normalizeSortToken(it.fileName)) }
        fun titleKey(game: GameItem) = tokens.getValue(game)[0]
        fun fileKey(game: GameItem) = tokens.getValue(game)[1]
        val sorted = when (state.sortOption) {
            HomeSortOption.PLATFORM -> filtered.sortedWith(
                compareBy<GameItem> { titleKey(it) }
                    .thenBy { fileKey(it) }
            )
            HomeSortOption.TITLE_ASC -> filtered.sortedWith(
                compareBy<GameItem> { titleKey(it) }
                    .thenBy { fileKey(it) }
            )
            HomeSortOption.TITLE_DESC -> filtered.sortedWith(
                compareByDescending<GameItem> { titleKey(it) }
                    .thenByDescending { fileKey(it) }
            )
            HomeSortOption.RECENT_DESC -> filtered.sortedWith(
                compareByDescending<GameItem> { it.lastModified }
                    .thenBy { titleKey(it) }
            )
            HomeSortOption.RECENT_ASC -> filtered.sortedWith(
                compareBy<GameItem> { it.lastModified }
                    .thenBy { titleKey(it) }
            )
            HomeSortOption.SIZE_DESC -> filtered.sortedWith(
                compareByDescending<GameItem> { it.fileSize }
                    .thenBy { titleKey(it) }
            )
            HomeSortOption.SIZE_ASC -> filtered.sortedWith(
                compareBy<GameItem> { it.fileSize }
                    .thenBy { titleKey(it) }
            )
        }
        val gamesByPath = snapshot.associateBy { it.path }
        val recentGames = recentEntries.mapNotNull { entry ->
            gamesByPath[entry.path]
        }.filter { game ->
            query.isBlank() ||
                normalizeSearchToken(game.title).contains(query) ||
                normalizeSearchToken(game.fileName).contains(query) ||
                normalizeSearchToken(game.serial).contains(query)
        }.filterLibraryPlatforms(state.platformFilter).takeIf { state.showRecentGames }.orEmpty()
        return sorted to recentGames
    }

    /**
     * Configured paths can be temporarily unreachable while FUSE/removable
     * storage finishes mounting at boot. Retry before treating a folder as
     * missing so Home does not ask for a folder that is already configured.
     */
    private suspend fun checkGameFolders(paths: List<String>, attempts: Int): GameFolderCheck =
        GameFolderCheck.of(paths) { isGameFolderAccessibleWithRetry(getApplication(), it, attempts) }

    private suspend fun isGameFolderAccessibleWithRetry(
        context: Application,
        path: String,
        attempts: Int
    ): Boolean {
        repeat(attempts) { attempt ->
            val accessible = withContext(Dispatchers.IO) {
                SetupValidator.isGameFolderAccessible(context, path)
            }
            if (accessible) return true
            if (attempt < attempts - 1) {
                delay(STARTUP_PATH_CHECK_DELAY_MS shl attempt)
            }
        }
        return false
    }

    private fun updateBootstrapState() {
        _uiState.update { it.copy(
            isBootstrapping = !libraryInitialized
        ) }
    }

    fun onCoverThemeChanged(darkTheme: Boolean) {
        if (coverThemeDark == null) {
            coverThemeDark = darkTheme
            return
        }
        if (coverThemeDark == darkTheme) return
        coverThemeDark = darkTheme
        handleCoverSourceChanged()
    }

    private fun syncMissingCovers() {
        if (EmulatorBridge.isVmActive()) {
            deferredCoverSync = true
            startDeferredWorkMonitor()
            return
        }
        coverSyncJob?.cancel()
        val context = getApplication<Application>()
        coverSyncJob = viewModelScope.launch(Dispatchers.IO) {
            val coverRepository = CoverArtRepository(context)
            var removedStalePaths = false
            synchronized(this@HomeViewModel) {
                val checked = allGames.map { game ->
                    val hasSerial = !game.serial.isNullOrBlank()
                    val resolvedCoverPath = coverRepository.findCachedCoverPath(
                        game.serial, title = game.coverLookupTitle, platform = game.platform
                    )
                    when {
                        coverRepository.isEmbeddedIconPath(game.coverArtPath) -> {
                            removedStalePaths = true
                            game.copy(coverArtPath = resolvedCoverPath)
                        }
                        coverRepository.isMissingManagedCover(game.coverArtPath) ||
                            customGameCoverRepository.isMissingCustomCover(game.coverArtPath) -> {
                            removedStalePaths = true
                            game.copy(coverArtPath = null)
                        }
                        hasSerial && resolvedCoverPath != null && resolvedCoverPath != game.coverArtPath &&
                            coverRepository.isManagedCoverCachePath(game.coverArtPath) -> {
                            removedStalePaths = true
                            game.copy(coverArtPath = resolvedCoverPath)
                        }
                        else -> game
                    }
                }
                // A library being made ready to show is dropped if the list is another one by then.
                if (removedStalePaths) allGames = checked
            }
            if (removedStalePaths) publishVisibleGames()
            val gamesToProcess = allGames.filter {
                it.coverArtPath == null || it.coverArtPath.startsWith("http") ||
                    !coverRepository.isCurrentCoverCachePath(it.coverArtPath)
            }
            if (gamesToProcess.isEmpty()) {
                if (removedStalePaths) {
                    currentLibraryRoot?.let { rootPath ->
                        libraryCacheRepository.save(rootPath, allGames, preferEnglishGameTitles)
                    }
                }
                return@launch
            }
            val semaphore = kotlinx.coroutines.sync.Semaphore(6)

            val shouldReschedule = AtomicBoolean(false)
            coroutineScope {
                gamesToProcess.forEach { game ->
                    launch {
                        semaphore.withPermit {
                            if (EmulatorBridge.isVmActive()) {
                                shouldReschedule.set(true)
                                return@withPermit
                            }
                            val downloadedCover = repository.downloadCoverForGame(game, context)
                            if (downloadedCover != null && downloadedCover != game.coverArtPath) {
                                synchronized(this@HomeViewModel) {
                                    allGames = allGames.map {
                                        if (it.path == game.path &&
                                            !customGameCoverRepository.isCustomCoverPath(it.coverArtPath))
                                            it.copy(coverArtPath = downloadedCover) else it
                                    }
                                }
                                publishVisibleGames()
                            }
                        }
                    }
                }
            }
            if (shouldReschedule.get()) {
                deferredCoverSync = true
                startDeferredWorkMonitor()
            }
            currentLibraryRoot?.let { rootPath ->
                libraryCacheRepository.save(rootPath, allGames, preferEnglishGameTitles)
            }
        }
    }

    private fun handleCoverSourceChanged() {
        val rootPath = currentLibraryRoot ?: return
        val context = getApplication<Application>()
        val coverRepository = CoverArtRepository(context)
        val customCoverRepository = CustomGameCoverRepository(context)

        viewModelScope.launch {
            withContext(Dispatchers.IO) { synchronized(this@HomeViewModel) {
                allGames = allGames.map { game ->
                    val currentPath = game.coverArtPath
                    if (customCoverRepository.isCustomCoverPath(currentPath)) {
                        return@map game
                    }
                    if (coverRepository.isManagedCoverCachePath(currentPath)) {
                        game.copy(coverArtPath = coverRepository.findCachedCoverPath(game.serial, title = game.coverLookupTitle, platform = game.platform))
                    } else {
                        game
                    }
                }
            } }
            publishVisibleGames()
            withContext(Dispatchers.IO) { libraryCacheRepository.save(rootPath, allGames, preferEnglishGameTitles) }
            requestLibraryScan(currentLibraryPaths)
        }
    }

    private fun handleCoverCacheCleared() {
        if (EmulatorBridge.isVmActive()) {
            deferredCoverSync = true
            startDeferredWorkMonitor()
            return
        }
        val rootPath = currentLibraryRoot ?: return
        val coverRepository = CoverArtRepository(getApplication())
        synchronized(this) {
            allGames = allGames.map { game ->
                if (coverRepository.isManagedCoverCachePath(game.coverArtPath)) {
                    game.copy(coverArtPath = null)
                } else {
                    game
                }
            }
        }
        publishVisibleGames()
        libraryCacheRepository.save(rootPath, allGames, preferEnglishGameTitles)
        syncMissingCovers()
    }

    private fun normalizeSearchToken(value: String?): String {
        if (value.isNullOrBlank()) return ""
        val normalized = Normalizer.normalize(value, Normalizer.Form.NFD)
        return normalized
            .replace(COMBINING_MARKS, "")
            .lowercase(Locale.ROOT)
            .replace(NON_WORD, " ")
            .trim()
    }

    private fun normalizeSortToken(value: String?): String {
        if (value.isNullOrBlank()) return ""
        val normalized = Normalizer.normalize(value, Normalizer.Form.NFD)
        return normalized
            .replace(COMBINING_MARKS, "")
            .lowercase(Locale.ROOT)
            .trim()
    }

    fun dismissWelcomeDialog() {
        viewModelScope.launch { preferences.setWelcomeDialogShown(true) }
    }

    fun dismissHardwareWarning() {
        viewModelScope.launch { preferences.setHardwareWarningShown(true) }
    }

    fun resetGeneratedCoreState() {
        if (!_uiState.value.showCoreResetDialog) return
        _uiState.update { it.copy(showCoreResetDialog = false) }
        viewModelScope.launch {
            withContext(Dispatchers.IO) {
                CoreMaintenanceRepository(getApplication()).resetGeneratedCoreState()
                preferences.setLastCoreBinaryFingerprint(resolveCoreFingerprint())
            }
            android.widget.Toast.makeText(
                getApplication(),
                com.sbro.emucored.R.string.core_update_reset_done,
                android.widget.Toast.LENGTH_SHORT
            ).show()
        }
    }

    fun dismissCoreResetPrompt() {
        if (!_uiState.value.showCoreResetDialog) return
        _uiState.update { it.copy(showCoreResetDialog = false) }
        viewModelScope.launch {
            withContext(Dispatchers.IO) {
                preferences.setLastCoreBinaryFingerprint(resolveCoreFingerprint())
            }
        }
    }

    private suspend fun resolveCoreFingerprint(): String? =
        pendingCoreFingerprint ?: CoreBinaryFingerprint.current(getApplication())

    fun purchasePro(
        activity: Activity,
        tier: ProPurchaseTier = ProPurchaseTier.BASE
    ) {
        proPurchaseManager.purchase(activity, tier)
    }

    fun clearProPurchaseMessage() {
        proPurchaseManager.clearMessage()
    }
}

// Compiled once: search normalizes three fields of every game on each keystroke.
private val COMBINING_MARKS = Regex("\\p{InCombiningDiacriticalMarks}+")
private val NON_WORD = Regex("[^\\p{L}\\p{N}]+")

private fun HomeLibraryViewMode.toPreferenceValue(): Int = when (this) {
    HomeLibraryViewMode.GRID -> 0
    HomeLibraryViewMode.LIST -> 1
    HomeLibraryViewMode.SHELF -> 2
}
