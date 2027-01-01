package com.mw2.recomp

import android.app.DownloadManager
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.view.InputDevice
import android.widget.Button
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AlertDialog
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.util.Locale
import kotlin.concurrent.thread
import org.json.JSONArray

/**
 * The launcher: is the game installed, which driver will be used, and the
 * button that starts it. It runs in its own process, separate from the game
 * (see the manifest), so that ending a run -- which means killing the
 * game's process -- leaves this one standing.
 *
 * It is written so that it cannot fail to appear. The native library is not
 * needed to draw this screen and is loaded in a guarded step afterwards: a
 * library that will not load leaves a launcher that says so, with the log
 * and the last crash still reachable, rather than an app that vanishes.
 */
class MainActivity : PadActivity() {

    private lateinit var prefs: Prefs
    private lateinit var status: TextView
    private lateinit var footer: TextView
    private lateinit var play: Button
    private lateinit var groupPlay: android.view.ViewGroup
    private lateinit var groupExtras: android.view.ViewGroup
    private lateinit var secondButton: Button
    private lateinit var botsButton: Button
    private lateinit var zombiesButton: Button
    private lateinit var dlcButton: Button
    private lateinit var packLevelsButton: Button
    private lateinit var repairButton: Button
    private lateinit var modsButton: Button
    private lateinit var tu6Button: Button
    private lateinit var updatesButton: Button
    private lateinit var quitButton: Button
    private lateinit var detailTitle: TextView
    private lateinit var detailText: TextView
    private lateinit var detailScroll: android.widget.ScrollView
    private lateinit var versionTag: TextView
    private lateinit var directLaunchSwitch: androidx.appcompat.widget.SwitchCompat
    /** The disc image an app of one title would install from: a path, or the document the player chose for the build. */
    private var detectedImage: String? = null

    /**
     * This game's disc images on the device and its memory cards
     * (DiscImage.search), from the last search to end; a search is made
     * each time the launcher comes to the front with something to install.
     */
    private var searched: DiscImage.Found? = null
    private var searching = false

    /** When the artwork on screen was taken from the disc's package; 0 while it is the haze. */
    @Volatile
    private var artShown = 0L

    /** The game version this app plays, as the version line names it. */
    private var discVersion = ""

    /** The version line without what a title update in use adds to it ([withUpdate]): the app's version and the disc's. */
    private var versionLine = ""

    /**
     * [text] with the title update Call of Duty 4's multiplayer is played as
     * while the player's own package of it is in use (Add DLC): the disc's
     * version is then the campaign's alone. The other games' lines stay as
     * they were.
     */
    private fun withUpdate(text: String): String = UpdateNeeds.versionLine(text, Title.titleId, Title.isCod4 && TitleUpdate.inUse)

    /** Whether the detail card is the Play entry's, which changes when an install finishes. */
    private var detailIsPlay = false

    /** Whether the guided setup was opened by itself since this launcher started: it is not put in front of a player twice. */
    private var setupOpened = false

    /** The guided setup was asked for by itself in this launcher instance and may be waiting for the graphics check or its screen. */
    private var setupRequested = false

    /** The guided setup (SetupActivity): its last screen's Play comes back here, to the one way a run is started. */
    private val setup = registerForActivityResult(androidx.activity.result.contract.ActivityResultContracts.StartActivityForResult()) { result ->
        if (result.resultCode == RESULT_OK) launch(firstTitle)
    }

    /** What the large button starts: the campaign, where the app carries it. */
    private val firstTitle = Title.carried.first()

    /** The multiplayer, in the app that carries the whole game. */
    private val secondTitle = Title.carried.getOrNull(1)

    private var nativeReady = false
    private var hasAutoLaunched = false
    private lateinit var displayNotice: TextView
    private val handler = android.os.Handler(android.os.Looper.getMainLooper())

    // The system grants or refuses the mode asked for a moment after the
    // window has it, and the player mends the setting with the launcher
    // still up: the notice follows the display.
    private val displayListener = object : android.hardware.display.DisplayManager.DisplayListener {
        override fun onDisplayAdded(displayId: Int) = Unit
        override fun onDisplayRemoved(displayId: Int) = Unit
        override fun onDisplayChanged(displayId: Int) {
            if (displayId == shownDisplay()?.displayId) showDisplayHeld()
        }
    }

    private val downloadDone = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            val id = intent.getLongExtra(DownloadManager.EXTRA_DOWNLOAD_ID, -1)
            if (id < 0 || id != prefs.pendingUpdate?.downloadId) return
            // The installer is opened from the front only. From the background Android 10 and later refuses the
            // launch without a word, and some makers' systems (Xiaomi's, by default) block it unless the app may
            // pop up there: the update was lost with its id. The request stays with the preferences, and onResume
            // does this when the player is back.
            if (lifecycle.currentState.isAtLeast(androidx.lifecycle.Lifecycle.State.RESUMED)) resumeUpdate()
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // The launcher's process is often ended under a run for its memory,
        // and the launcher the player quits to is then a new one made from
        // what was saved: it has done its direct launch, or been through an
        // install that started the game, and must not start it again.
        hasAutoLaunched = savedInstanceState?.getBoolean(STATE_AUTO_LAUNCHED) ?: false
        setupOpened = savedInstanceState?.getBoolean(STATE_SETUP_OPENED) ?: false
        setContentView(R.layout.activity_main)
        prefs = Prefs(this)
        // Before anything reads the driver choice (refresh() applies it, and
        // the :game process reads it when the run starts): on a Qualcomm
        // phone whose player has not picked a driver, the one this build
        // carries becomes the default.
        DriverStore(this).installBundledDefault(prefs)

        status = findViewById(R.id.status)
        footer = findViewById(R.id.footer)
        play = findViewById(R.id.play)
        groupPlay = findViewById(R.id.group_play)
        groupExtras = findViewById(R.id.group_extras)
        secondButton = findViewById(R.id.other_app)
        botsButton = findViewById(R.id.entry_bots)
        zombiesButton = findViewById(R.id.entry_zombies)
        dlcButton = findViewById(R.id.entry_dlc)
        packLevelsButton = findViewById(R.id.entry_pack_levels)
        repairButton = findViewById(R.id.entry_repair)
        modsButton = findViewById(R.id.entry_mods)
        tu6Button = findViewById(R.id.entry_tu6)
        updatesButton = findViewById(R.id.entry_updates)
        quitButton = findViewById(R.id.entry_quit)
        detailTitle = findViewById(R.id.detail_title)
        detailText = findViewById(R.id.detail_text)
        detailScroll = findViewById(R.id.detail_scroll)
        versionTag = findViewById(R.id.version_tag)
        directLaunchSwitch = findViewById(R.id.direct_launch_switch)
        displayNotice = findViewById(R.id.display_notice)
        getSystemService(android.hardware.display.DisplayManager::class.java)
            .registerDisplayListener(displayListener, handler)
        try {
            val info = packageManager.getPackageInfo(packageName, 0)
            val name = info.versionName ?: ""
            val code = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) info.longVersionCode.toInt()
            else info.versionCode
            val tu = BuildConfig.MW2_TU.uppercase()
            discVersion = when {
                // The disc's executables as the player's title update 5 makes them (TitleUpdate.required).
                Title.isBo3 -> "NEWEST TITLE UPDATE"
                Title.isMw3 || Title.isCod4 || Title.isAw || Title.isWaw || Title.isBo1 || Title.isBo2 -> "DISC VERSION"
                isTu6() -> "TITLE UPDATE 6"
                else -> "DISC VERSION 1.0.557"
            }
            versionLine = "$name · vcode $code · $tu · $discVersion"
            versionTag.text = withUpdate(versionLine)
        } catch (_: Throwable) {
        }
        // The About screen: the notice and the one-line ask for a star.
        versionTag.setOnClickListener { About.show(this) }
        // TU6 apps offer the TU0 archives instead (PC launcher parity).
        if (isTu6()) tu6Button.text = getString(R.string.entry_tu0)
        // MW3 has one game version, and Modern Warfare 2's one app is the
        // disc's version alone: no other to point at.
        if (Title.isMw3 || Title.both) tu6Button.visibility = android.view.View.GONE
        if (BuildConfig.UPDATE_REPO.isEmpty()) updatesButton.visibility = android.view.View.GONE

        directLaunchSwitch.isChecked = prefs.autoLaunch
        directLaunchSwitch.setOnCheckedChangeListener { _, isChecked ->
            prefs.autoLaunch = isChecked
        }

        play.setOnClickListener {
            select(play)
            // Until the game is set up the large button is the guided setup.
            if (Setup.guided && !Setup.complete(this)) {
                openSetup()
                return@setOnClickListener
            }
            showDetail(getString(R.string.play), playDetail())
            detailIsPlay = true
            launch(firstTitle)
        }
        // The app with the whole game: its multiplayer. An app of one title:
        // the other half of the game, when that app is installed, so the
        // campaign jumps straight into multiplayer and back, no home screen
        // in between.
        secondButton.setOnClickListener {
            select(secondButton)
            val second = secondTitle
            if (second != null) {
                showDetail(
                    getString(R.string.title_multiplayer),
                    getString(
                        when {
                            !Title.hasBots -> R.string.multiplayer_detail
                            Title.isMw3 -> R.string.multiplayer_detail_bots
                            else -> R.string.multiplayer_detail_bots_only
                        },
                    ),
                )
                launch(second)
            } else {
                launchOtherApp()
            }
        }
        zombiesButton.setOnClickListener {
            select(zombiesButton)
            showDetail(getString(R.string.entry_zombies), getString(R.string.zombies_detail))
            // Black Ops II's Zombies are its multiplayer's executable in another
            // mode, which one byte of the launch data names: the campaign's
            // startZombies leaves it, and our campaign's menu never shows that
            // choice, so the launcher starts it (docs/BO2-BRINGUP.md).
            if (Title.isBo2) {
                if (Title.MULTIPLAYER.installed(prefs.gameDirectory)) startGame(Title.MULTIPLAYER, Title.bo2ZombiesLaunchData)
                return@setOnClickListener
            }
            // Ghosts' Extinction and Squads are its multiplayer's executable
            // in another mode, which the campaign's main menu names in the
            // launch data it starts it with (docs/GHOSTS-BRINGUP.md): the
            // player picks one here.
            if (Title.isGhosts) {
                if (Title.MULTIPLAYER.installed(prefs.gameDirectory)) pickMode()
                return@setOnClickListener
            }
            // World at War's are levels of its campaign's executable: the
            // disc's one, which the menus list once the campaign is finished,
            // and those of the player's packs, which they never list. Black
            // Ops' three are levels of its campaign's executable too
            // (runtime/waw_zombies.cpp). The player picks one of several.
            if (Title.isWaw || Title.isBo1) {
                if (Title.CAMPAIGN.installed(prefs.gameDirectory)) pickZombies()
                return@setOnClickListener
            }
            if (Title.MULTIPLAYER.installed(prefs.gameDirectory)) startGame(Title.MULTIPLAYER, TitleUpdate.zombiesLaunchData)
        }
        dlcButton.setOnClickListener {
            select(dlcButton)
            showDetail(getString(R.string.dlc_title), getString(if (Dlc.takesUpdate) R.string.dlc_detail_update else R.string.dlc_detail))
            startActivity(Intent(this, DlcActivity::class.java))
        }
        packLevelsButton.setOnClickListener {
            select(packLevelsButton)
            showDetail(getString(R.string.entry_pack_levels), getString(R.string.pack_levels_detail))
            val levels = Dlc.levels(this)
            PadScreens.dialog(this)
                .setTitle(R.string.entry_pack_levels)
                .setItems(levels.map { it.name }.toTypedArray()) { _, which -> startGame(Title.CAMPAIGN, level = levels[which].level) }
                .setNegativeButton(R.string.cancel, null)
                .show()
        }
        botsButton.setOnClickListener {
            select(botsButton)
            showDetail(getString(R.string.bots_title), botsDetail())
            showBots()
        }
        // What the guided setup does for the player, for one who wants it
        // done another way: another disc image or the files copied in
        // (InstallActivity), the game code built again or paused
        // (BuildActivity).
        repairButton.setOnClickListener {
            select(repairButton)
            showDetail(getString(R.string.entry_repair), getString(R.string.repair_detail))
            val screens = buildList {
                add(R.string.repair_files to InstallActivity::class.java)
                if (GameBuild.offered(this@MainActivity)) add(R.string.repair_build to BuildActivity::class.java)
            }
            PadScreens.dialog(this)
                .setTitle(R.string.entry_repair)
                .setItems(screens.map { getString(it.first) }.toTypedArray()) { _, which ->
                    startActivity(Intent(this, screens[which].second))
                }
                .setNegativeButton(R.string.cancel, null)
                .show()
        }
        findViewById<Button>(R.id.driver).setOnClickListener {
            select(it as Button)
            showDetail(
                getString(R.string.graphics_driver),
                getString(R.string.driver_hint),
            )
            startActivity(Intent(this, DriverActivity::class.java))
        }
        findViewById<Button>(R.id.settings).setOnClickListener {
            select(it as Button)
            showDetail(getString(R.string.entry_settings), getString(R.string.settings_detail))
            startActivity(Intent(this, SettingsActivity::class.java))
        }
        findViewById<Button>(R.id.entry_achievements).setOnClickListener {
            select(it as Button)
            showDetail(getString(R.string.achievements_title), getString(R.string.achievements_detail))
            startActivity(Intent(this, AchievementsActivity::class.java))
        }
        findViewById<Button>(R.id.log).setOnClickListener {
            select(it as Button)
            showDetail(getString(R.string.view_log), "")
            showLog()
        }
        // The bug report's form, with what it asks of the app filled in.
        findViewById<Button>(R.id.entry_report).setOnClickListener {
            select(it as Button)
            showDetail(getString(R.string.report_problem_title), getString(R.string.report_problem_detail))
            LogShare.report(this) { wholeLog() }
        }
        // Help, news and requests on the project's Discord; bugs go through the form above.
        findViewById<Button>(R.id.entry_discord).setOnClickListener {
            select(it as Button)
            showDetail(getString(R.string.entry_discord), getString(R.string.discord_detail))
            Discord.open(this)
        }
        modsButton.setOnClickListener {
            select(modsButton)
            showDetail(getString(R.string.entry_mods), getString(R.string.mods_own_files) + "\n\n" + getString(R.string.mods_detail_phone))
            startActivity(
                Intent(this, SettingsActivity::class.java).apply {
                    putExtra(SettingsActivity.EXTRA_TAB, SettingsActivity.TAB_FILES)
                },
            )
        }
        tu6Button.setOnClickListener {
            select(tu6Button)
            // Mirror of the PC launcher's GET TU6/GET TU0 entry: each build
            // points at the other game version's archives. Same-version rule:
            // TU0 plays only with TU0, TU6 only with TU6.
            if (isTu6()) {
                tu6Button.text = getString(R.string.entry_tu0)
                showDetail(getString(R.string.entry_tu0), getString(R.string.tu0_detail_phone))
            } else {
                showDetail(getString(R.string.entry_tu6), getString(R.string.tu6_detail_phone))
            }
            openReleasesPage()
        }
        updatesButton.setOnClickListener {
            select(updatesButton)
            showDetail(getString(R.string.check_updates), "")
            checkForUpdates(manual = true)
        }
        quitButton.setOnClickListener {
            select(quitButton)
            finishAndRemoveTask()
        }

        // Whatever killed the app last time, shown before anything else is
        // attempted -- it may well be about to happen again.
        val crash = Trail.lastCrash(this)
        if (crash.isNotEmpty()) showLastCrash(crash)

        // The library is loaded after the screen exists, so a failure here
        // is reported rather than fatal.
        nativeReady = NativeBridge.launcher(this)
        Trail.clear(this)
        // Exported: the broadcast comes from the system's download provider,
        // which is another app, and a receiver that is not exported never
        // hears it (the update then sat downloaded and uninstalled). What it
        // acts on is only this activity's own download, by its id.
        ContextCompat.registerReceiver(
            this, downloadDone,
            android.content.IntentFilter(DownloadManager.ACTION_DOWNLOAD_COMPLETE),
            ContextCompat.RECEIVER_EXPORTED,
        )
        // What the multiplayer kept when it was an app of its own, where the
        // system lets this app read it. Off the main thread: it is files.
        val gameDirectory = File(
            prefs.gameDirectory.ifEmpty { File(getExternalFilesDir(null) ?: filesDir, "game").absolutePath },
        )
        thread(name = "old-saves", isDaemon = true) { OldMultiplayerApp.adoptSaves(gameDirectory) }
        checkForUpdates()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putBoolean(STATE_AUTO_LAUNCHED, hasAutoLaunched)
        outState.putBoolean(STATE_SETUP_OPENED, setupOpened)
    }

    override fun onDestroy() {
        handler.removeCallbacksAndMessages(null)
        getSystemService(android.hardware.display.DisplayManager::class.java)
            .unregisterDisplayListener(displayListener)
        try {
            unregisterReceiver(downloadDone)
        } catch (_: Throwable) {
        }
        super.onDestroy()
    }

    private fun shownDisplay(): android.view.Display? =
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) display
        else {
            @Suppress("DEPRECATION")
            windowManager.defaultDisplay
        }

    /**
     * The notice that the system holds the screen under the FPS limit, with
     * where to mend it, or none. In the game it is a toast that is gone in a
     * few seconds (GameActivity.sayDisplayHeld), and a player who missed it
     * had 60 frames a second on a 120 Hz screen with nothing to say why.
     */
    private fun showDisplayHeld() {
        val limit = prefs.runLimit
        val now = DisplayRate.heldAt(shownDisplay(), limit)
        if (now == null) {
            displayNotice.visibility = android.view.View.GONE
            return
        }
        var text = getString(R.string.display_held_launcher, Math.round(now), limit)
        if (Build.MANUFACTURER.equals("AYN", ignoreCase = true)) {
            text += " " + getString(R.string.display_held_ayn)
        }
        displayNotice.text = text
        displayNotice.visibility = android.view.View.VISIBLE
    }

    override fun onResume() {
        super.onResume()
        // The game code this version of the app expects, built by itself when
        // the code on the device is not it; and a build the system ended
        // carries on (GameUpdate.kt). What it does is shown as it goes.
        GameUpdate.consider(this)
        // The last run's performance report, for a player who chose to send
        // them, and the question itself once a first session has been played
        // (PerfReports.kt).
        PerfReports.onLauncher(this)
        handler.removeCallbacks(buildTick)
        handler.postDelayed(buildTick, BUILD_TICK_MS)
        showArt()
        searchDiscs()
        refresh()
        // The driver the app chooses by itself, when something it was chosen
        // for has changed, and what the last run said of the one in use
        // (DriverAuto.kt).
        considerGraphicsCheck()
        considerDriver()
        // The game's own disc read error, which ends the run without a word
        // of its own: said here, once (DirtyDisc.kt).
        considerDirtyDisc()
        // A game played from an image it has lost takes it again from
        // wherever it lies on the device (DiscRecovery.kt).
        considerLostDisc()
        // The launcher asks for the mode the game will ask for (the limit may
        // have been changed in Settings since), and says so when the system
        // has not given it after the moment a mode change takes.
        DisplayRate.request(window, shownDisplay(), prefs.runLimit)
        handler.postDelayed({ showDisplayHeld() }, DISPLAY_SETTLE_MS)
        // Back from an install the Play card started: it said a disc was
        // found, and the game is there now.
        if (detailIsPlay) detailText.text = playDetail()
        // An update the player asked for: back from the install-permission screen with the download still to ask
        // for, or from a run (the process is often ended under one) with a download that finished meanwhile.
        resumeUpdate()
    }

    private var driverBusy = false
    private var driverPassDone = false
    private var driverAskedFor = ""

    /**
     * The app's own choice of driver, off the main thread: the runs since
     * the last look are counted against their drivers, the choice is made
     * again when the app, the catalog or the system changed, a player whose
     * own choice does not run the game is asked about the recommended one
     * (DriverRescue), and what came of it is said. [allowMetered]: the
     * player agreed to a download on mobile data. [force]: choose again
     * even though nothing has changed.
     */
    private fun considerDriver(allowMetered: Boolean = false, force: Boolean = false) {
        if (driverBusy) return
        driverBusy = true
        thread(name = "driver-auto", isDaemon = true) {
            var after: String? = null
            var lost: DriverAuto.LostTold? = null
            var outcome: DriverAuto.Outcome? = null
            var rescue: DriverRescue.Offer? = null
            var unsupported = false
            try {
                after = DriverAuto.afterRun(this, prefs)
                lost = DriverAuto.afterLostDevice(this, prefs)
                outcome = DriverAuto.run(this, prefs, allowMetered, force)
                rescue = DriverRescue.offer(this, prefs)
                // A phone the first-screen check told that no driver can run the game gets that screen, and not this pass's
                // "no driver passed" besides.
                unsupported = GraphicsPreflight.known(prefs, GraphicsPreflight.currentKey(this)) is GraphicsPreflight.Decision.Screen
            } catch (error: Throwable) {
                DriverAuto.log(this, "the choice could not be made: $error")
            }
            runOnUiThread {
                driverBusy = false
                driverPassDone = true
                if (isFinishing || isDestroyed) return@runOnUiThread
                // A start that waited for this answer (gateOnDriver) is made now.
                val waiting = pendingStart
                pendingStart = null
                waiting?.invoke()
                val notice = prefs.driverNotice
                if (notice.isNotEmpty()) prefs.driverNotice = ""
                val told = lost
                val message = listOfNotNull(notice.ifEmpty { null }, after, told?.message, outcome?.message.takeIf { !unsupported }).distinct().joinToString("\n\n")
                if (message.isNotEmpty() && gateDialog?.isShowing != true) {
                    refresh()
                    val dialog = PadScreens.dialog(this)
                        .setTitle(R.string.graphics_driver)
                        .setMessage(message)
                        .setPositiveButton(R.string.close, null)
                        .also { builder -> if (told != null) builder.setNeutralButton(R.string.share_log, null) }
                        .show()
                    if (told != null) {
                        // Told: not again. Sharing leaves the message up; the report carries the driver's own error file.
                        prefs.deviceLostTold = told.key
                        dialog.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener {
                            LogShare.share(this, LogSummary.whole(this, safely("") { NativeBridge.nativeLogTail() }))
                        }
                    }
                }
                val wanted = outcome?.wantsDownload
                if (wanted != null && wanted.id != driverAskedFor) {
                    driverAskedFor = wanted.id
                    PadScreens.dialog(this)
                        .setTitle(R.string.driver_download_title)
                        .setMessage(getString(R.string.driver_download_ask, wanted.name, String.format(Locale.US, "%.1f", wanted.size / (1024.0 * 1024.0))))
                        .setNegativeButton(R.string.driver_download_later, null)
                        .setPositiveButton(R.string.driver_fetch) { _, _ -> considerDriver(allowMetered = true) }
                        .show()
                }
                rescue?.let(::askRescue)
            }
        }
    }

    // ---- the graphics check at the first screen (GraphicsPreflight.kt) ----------

    /** What the check found on this phone, null until it has in this process. */
    private var graphicsDecision: GraphicsPreflight.Decision? = null
    private var graphicsKey = ""
    private var graphicsContinued = false
    private var graphicsBusy = false
    private var graphicsDialog: AlertDialog? = null

    /** What was asked for while the check ran (afterGraphicsCheck): done when the player says Continue anyway, or at once where nothing is missing. */
    private var afterGraphics: (() -> Unit)? = null

    /** An "Update available" notice that came while the first screen's check is running or its screen is up: not stacked over it. */
    private var pendingUpdateNotice: (() -> Unit)? = null

    /**
     * Shows [show] (the update notice) once the graphics check has had its say: at once where it found nothing, after the
     * screen where the player took Continue anyway, and never where the phone cannot run the game and the player has not
     * (a newer app is no use to it; Check for updates in the menu still asks).
     */
    private fun whenGraphicsSettled(show: () -> Unit) {
        pendingUpdateNotice = show
        releaseUpdateNotice()
    }

    private fun releaseUpdateNotice() {
        val notice = pendingUpdateNotice ?: return
        val decision = graphicsDecision ?: return
        if (decision is GraphicsPreflight.Decision.Screen && !graphicsContinued) return
        pendingUpdateNotice = null
        if (!isFinishing && !isDestroyed) notice()
    }

    /**
     * The phone's own graphics driver against the features the renderer requires, before the disc step: off the
     * main thread, once for each app, catalogue and system build (GraphicsPreflight.known). Its answer is a
     * screen where no driver can run the game, and nothing otherwise.
     */
    private fun considerGraphicsCheck() {
        if (graphicsBusy || graphicsDecision != null) return
        graphicsBusy = true
        thread(name = "graphics-check", isDaemon = true) {
            var key = ""
            var decision: GraphicsPreflight.Decision = GraphicsPreflight.Decision.None
            try {
                key = GraphicsPreflight.currentKey(this)
                decision = GraphicsPreflight.known(prefs, key) ?: GraphicsPreflight.check(this, prefs)
            } catch (error: Throwable) {
                DriverAuto.log(this, "first-screen check: it could not be made: $error")
            }
            runOnUiThread {
                graphicsBusy = false
                graphicsKey = key
                graphicsContinued = GraphicsPreflight.continued(prefs, key)
                graphicsDecision = decision
                if (isFinishing || isDestroyed) return@runOnUiThread
                val waiting = afterGraphics
                afterGraphics = null
                if (decision is GraphicsPreflight.Decision.Screen && !graphicsContinued) {
                    showGraphicsScreen(decision.found, waiting)
                } else if (waiting != null) {
                    waiting.invoke()
                    refresh()
                }
                releaseUpdateNotice()
            }
        }
    }

    /**
     * Runs [next] (the guided setup, the install screen) when the phone's graphics check allows it: at once where it
     * is known and finds nothing, after the check where it is running, and after Continue anyway where it found
     * a required feature missing.
     */
    private fun afterGraphicsCheck(next: () -> Unit) {
        val decision = graphicsDecision
        when {
            decision == null -> {
                afterGraphics = next
                status.text = getString(R.string.driver_checking)
                considerGraphicsCheck()
            }
            decision is GraphicsPreflight.Decision.Screen && !graphicsContinued -> showGraphicsScreen(decision.found, next)
            else -> next()
        }
    }

    /**
     * The one screen for a phone that cannot run the game: what no setting or driver can change and what the games
     * need, then the chip, the driver and the missing feature. Continue anyway lets the player on, for a verdict may
     * be wrong; it is remembered for this app, catalogue and system build. The buttons are in the scrolling body and not
     * in the dialog's own bar: at the largest font in landscape that bar stacks three buttons and cuts two off (K56,
     * font scale 2.0).
     */
    private fun showGraphicsScreen(found: GraphicsPreflight.Found, next: (() -> Unit)?) {
        if (graphicsDialog?.isShowing == true) return
        DriverAuto.log(this, "first-screen check: the screen is shown (${found.missing})")
        graphicsDialog = ScrollDialog.show(
            this,
            R.string.graphics_check_title,
            getString(R.string.graphics_check_message, found.chip, found.driver, found.missing),
            listOf(
                ScrollDialog.Action(R.string.graphics_check_continue, bold = true) {
                    graphicsContinued = true
                    prefs.graphicsCheckContinued = graphicsKey
                    DriverAuto.log(this, "first-screen check: the player continues anyway (${found.missing})")
                    next?.invoke()
                    releaseUpdateNotice()
                },
                // Sharing leaves the screen up.
                ScrollDialog.Action(R.string.share_log, dismisses = false) {
                    LogShare.share(this, LogSummary.whole(this, safely("") { NativeBridge.nativeLogTail() }))
                },
                ScrollDialog.Action(R.string.close),
            ),
            // Closed without Continue anyway: the launcher is as it was, and says what it is waiting for no more.
            onDismiss = { refresh() },
        )
    }

    private var pendingStart: (() -> Unit)? = null
    private var gateDialog: AlertDialog? = null

    /**
     * True when the run is not started now. Either the driver in use has not
     * been tested yet and its pass is still running (the start waits for the
     * answer: considerDriver), or it failed the app's test and the player is
     * told before the run rather than shown a black screen after it
     * (DriverGate: cases C0127, C0132). [again] starts the run once more,
     * after the wait or the player's word.
     */
    private fun gateOnDriver(again: () -> Unit): Boolean {
        val (_, id) = DriverAuto.current(this, prefs)
        val verdict = prefs.driverVerdicts[id]
        // Also before the pass has begun: "Start the game when the app opens" starts the run in onResume
        // before considerDriver does, and a driver nothing is known of yet would then run without the form
        // its test finds (MW2_DRIVER_FORM: a Mali r32p0 to r34p0 with no form draws black).
        if (verdict == null && (driverBusy || !driverPassDone)) {
            pendingStart = again
            status.text = getString(R.string.driver_checking)
            if (!driverBusy) considerDriver()
            return true
        }
        val accepted = prefs.driverAccepted.let { if (it.startsWith("$id\t")) it.substringAfter('\t') else "" }
        val ask = DriverGate.decide(verdict, accepted) as? DriverGate.Decision.Ask ?: return false
        // The first screen told the player this very failure (a required feature missing, GraphicsPreflight) and they tapped
        // Continue anyway: the game starts, and the second dialog for the same reason is not shown.
        if (GraphicsPreflight.gateSpared(ask.why, GraphicsPreflight.continuedAtLastCheck(prefs))) {
            DriverAuto.log(this, "the game is started on $id although its test failed: ${ask.why} (the player took Continue anyway at the first screen)")
            return false
        }
        if (gateDialog?.isShowing == true) return true
        DriverAuto.log(this, "the game is not started on $id: its test failed: ${ask.why}")
        val dialog = PadScreens.dialog(this)
            .setTitle(R.string.driver_gate_title)
            .setMessage(getString(R.string.driver_gate_message, DriverGate.plain(ask.why), DeviceInfo.gpu(this)))
            .setPositiveButton(R.string.close, null)
            .setNeutralButton(R.string.share_log, null)
            .setNegativeButton(R.string.driver_gate_try) { _, _ ->
                prefs.driverAccepted = "$id\t${ask.why}"
                DriverAuto.log(this, "the player starts on $id although its test failed: ${ask.why}")
                again()
            }
            .show()
        gateDialog = dialog
        // Sharing leaves the message up, as the run's own messages do.
        dialog.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener {
            LogShare.share(this, LogSummary.whole(this, safely("") { NativeBridge.nativeLogTail() }))
        }
        return true
    }

    private var dirtyDiscDialog: AlertDialog? = null

    /**
     * The last run ended at the game's own "dirty disc": it could not read
     * part of the disc image. Said once per run, off the main thread for the
     * log and the images, with what to do and that it is not the driver.
     */
    private fun considerDirtyDisc() {
        if (dirtyDiscDialog?.isShowing == true) return
        thread(name = "dirty-disc", isDaemon = true) {
            val pid = try {
                DirtyDisc.pending(this, prefs)
            } catch (_: Throwable) {
                null
            } ?: return@thread
            val images = DirtyDisc.images(this, prefs)
            val message = DirtyDisc.message(this, images)
            runOnUiThread {
                if (isFinishing || isDestroyed || dirtyDiscDialog?.isShowing == true || prefs.dirtyDiscSeen == pid) return@runOnUiThread
                prefs.dirtyDiscSeen = pid
                val builder = PadScreens.dialog(this)
                    .setTitle(R.string.dirty_disc_title)
                    .setMessage(message)
                    .setPositiveButton(R.string.close, null)
                    .setNeutralButton(R.string.view_log, null)
                // An image that is the supported disc byte for byte is not the cause: no other is asked for.
                if (!DirtyDisc.imagesVerified(images)) {
                    builder.setNegativeButton(R.string.setup_disc_pick_other) { _, _ ->
                        startActivity(Intent(this, if (Setup.guided && !Setup.complete(this)) SetupActivity::class.java else InstallActivity::class.java))
                    }
                }
                val dialog = builder.show()
                dirtyDiscDialog = dialog
                dialog.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener { showLog() }
            }
        }
    }

    private var lostDiscBusy = false

    /**
     * The game folder holds the executables alone and no disc image is set:
     * the image is looked for down the storage and taken again, off the main
     * thread. The run does the quick look itself (GameActivity) and asks for
     * the image when neither found it.
     */
    private fun considerLostDisc() {
        if (lostDiscBusy || !DiscRecovery.needed(prefs.gameDirectory, prefs.discImage)) return
        lostDiscBusy = true
        thread(name = "lost-disc", isDaemon = true) {
            val image = try {
                DiscRecovery.recover(this, prefs, deep = true)
            } catch (_: Throwable) {
                null
            }
            runOnUiThread {
                lostDiscBusy = false
                if (image != null && !isFinishing && !isDestroyed) refresh()
            }
        }
    }

    private var rescueDialog: AlertDialog? = null

    /**
     * The player's own driver does not run the game here: what happened, the
     * driver recommended for this phone, and the choice -- never a switch
     * without it. The log is a button away and leaves the question up.
     */
    private fun askRescue(offer: DriverRescue.Offer) {
        if (rescueDialog?.isShowing == true) return
        val builder = PadScreens.dialog(this)
            .setTitle(R.string.driver_rescue_title)
            .setCancelable(false)
            .setNeutralButton(R.string.view_log, null)
            .setNegativeButton(R.string.driver_rescue_keep) { _, _ ->
                thread(name = "driver-rescue", isDaemon = true) { DriverRescue.keep(this, prefs, offer) }
            }
        if (offer.recommended != null) {
            builder.setMessage(getString(R.string.driver_rescue_message, offer.name, offer.why, offer.recommended))
                .setPositiveButton(R.string.driver_rescue_use) { _, _ ->
                    thread(name = "driver-rescue", isDaemon = true) {
                        DriverRescue.useRecommended(this, prefs, offer)
                        runOnUiThread { if (!isFinishing && !isDestroyed) considerDriver(force = true) }
                    }
                }
        } else {
            builder.setMessage(getString(R.string.driver_rescue_nothing_else, offer.name, offer.why))
        }
        val dialog = builder.show()
        rescueDialog = dialog
        dialog.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener { showLog() }
    }

    override fun onPause() {
        handler.removeCallbacks(buildTick)
        super.onPause()
    }

    /** A build of the game code was under way when the launcher last looked. */
    private var sawBuilding = false

    /**
     * While the launcher is in front: the build's progress on the large
     * button and in the status, the launcher as it is with the new code
     * once the build has ended, and Android's question about the toolchain
     * package, which a build in the background could not put
     * (ToolchainInstall).
     */
    private val buildTick = object : Runnable {
        override fun run() {
            val building = GameBuildService.State(this@MainActivity).wanted
            if (building) {
                ToolchainInstall.ask(this@MainActivity)
                if (Setup.guided) showSetup(Setup.step(this@MainActivity))
            } else if (sawBuilding) {
                refresh()
            }
            sawBuilding = building
            handler.postDelayed(this, BUILD_TICK_MS)
        }
    }

    /** The guided setup, after the first screen's graphics check has had its say (afterGraphicsCheck): the disc step is the one it spares a player. */
    private fun openSetup() = afterGraphicsCheck {
        setupOpened = true
        setup.launch(Intent(this, SetupActivity::class.java))
    }

    /** The large button's two lines: what it does, and under it, smaller, what that is. */
    private fun largeButton(first: String, second: String) {
        play.text = android.text.SpannableString("$first\n$second").apply {
            setSpan(android.text.style.RelativeSizeSpan(0.6f), first.length + 1, length, 0)
        }
    }

    /**
     * The game is not set up, or an update of the app needs it built again:
     * the large button is the guided setup, and says how far it is; the
     * status, in a line, what is in the way.
     */
    private fun showSetup(step: Setup.Step) {
        val state = GameBuildService.State(this)
        val now = GameBuild.progress
        val updating = GameBuild.outdated(this)
        val lost = Setup.lostDisc(this)
        val stepLine = getString(R.string.setup_step, Setup.number(step), Setup.STEPS)
        play.isEnabled = true
        when {
            state.wanted && now.running ->
                largeButton(getString(if (updating) R.string.setup_button_updating else R.string.setup_button_building, Setup.percent(now)), getString(R.string.setup_button_watch))
            updating -> largeButton(getString(R.string.setup_button_update), getString(R.string.setup_button_update_hint))
            // Nothing done yet: a first start.
            step == Setup.Step.DISC && lost == null -> largeButton(getString(R.string.setup_button_start), getString(R.string.setup_button_start_hint))
            else -> largeButton(getString(R.string.setup_button_continue), stepLine)
        }
        status.text = when {
            ToolchainInstall.confirmation != null -> getString(R.string.update_code_confirm)
            state.wanted && now.running -> Setup.progressLine(this, now)
            lost != null -> getString(R.string.status_disc_lost, DiscImage.label(this, lost).substringAfterLast('/'))
            updating && GameUpdate.enabled(this) && !GameUpdate.batteryAllows(this) ->
                getString(R.string.status_update_charger, GameUpdate.batteryLevel(this))
            updating -> getString(R.string.status_update)
            step == Setup.Step.DISC -> getString(R.string.status_setup_disc)
            step == Setup.Step.SECOND_DISC -> getString(R.string.status_setup_second)
            step == Setup.Step.UPDATE -> getString(R.string.status_setup_update)
            else -> getString(R.string.status_setup_build)
        }
    }

    /**
     * The game's own artwork behind the menu once the game is installed
     * (DiscArt.kt), and the haze again when it is removed. On each return to
     * the launcher, because an install is what brings the picture; decoded
     * only when it is another picture than the one showing.
     */
    private fun showArt() {
        val gameDirectory = File(
            prefs.gameDirectory.ifEmpty { File(getExternalFilesDir(null) ?: filesDir, "game").absolutePath },
        )
        thread(name = "disc-art", isDaemon = true) {
            val file = DiscArt.backdrop(this, gameDirectory)
            val taken = file?.lastModified() ?: 0L
            if (taken == artShown) return@thread
            val picture = file?.let { android.graphics.BitmapFactory.decodeFile(it.absolutePath) }
            runOnUiThread {
                if (isDestroyed) return@runOnUiThread
                artShown = if (picture != null) taken else 0L
                findViewById<BackdropView>(R.id.backdrop).art = picture
                // The card lets the picture through; alone it would hide
                // the half of it the menu does not.
                findViewById<android.view.View>(R.id.detail_card).background.mutate().alpha = if (picture != null) 160 else 255
            }
        }
    }

    private fun refresh() {
        if (!nativeReady) {
            status.text = getString(
                R.string.status_library_missing,
                NativeBridge.loadError() ?: getString(R.string.unknown_reason),
            )
            play.isEnabled = false
            footer.text = getString(
                R.string.footer, device(), getString(R.string.driver_system),
                BuildConfig.BUILD_SHA, BuildConfig.BUILD_STAMP,
            )
            return
        }
        var gameDirectory = prefs.gameDirectory
        if (gameDirectory.isEmpty()) {
            val defaultGameDir = File(getExternalFilesDir(null) ?: filesDir, "game")
            if (firstTitle.installed(defaultGameDir.absolutePath)) {
                gameDirectory = defaultGameDir.absolutePath
                prefs.gameDirectory = gameDirectory
            }
        }
        val installed = firstTitle.installed(gameDirectory)
        refreshSecondEntry()
        refreshBotsEntry()
        // The player's own map packs, and Exo Zombies while the update they
        // need is in use. Compatibility Packs still to add are counted on
        // the entry itself: the multiplayer is the disc's until they are
        // there, and the title would not say why. Call of Duty 4's update
        // has neither: its multiplayer is the update's or the disc's, which
        // the version line says.
        TitleUpdate.refresh(this)
        versionTag.text = withUpdate(versionLine)
        dlcButton.visibility = if (installed && Dlc.offered) android.view.View.VISIBLE else android.view.View.GONE
        dlcButton.text = TitleUpdate.missingPacks.size.let { missing ->
            if (missing == 0) getString(R.string.entry_dlc) else getString(R.string.entry_dlc_missing, missing)
        }
        zombiesButton.visibility = if (installed && ((TitleUpdate.inUse && !Title.isCod4 && !Title.isWaw) || (Title.isGhosts && Title.MULTIPLAYER.installed(gameDirectory)) || ((Title.isWaw || Title.isBo1) && Title.CAMPAIGN.installed(gameDirectory)))) android.view.View.VISIBLE else android.view.View.GONE
        if (Title.isBo2) zombiesButton.visibility = if (installed && Title.MULTIPLAYER.installed(gameDirectory)) android.view.View.VISIBLE else android.view.View.GONE
        // Modern Warfare 3's Special Ops levels of the packs, which the
        // disc's menus have no entries for (docs/dlc.md).
        val packLevels = installed && Title.isMw3 && Title.CAMPAIGN.carried && Title.CAMPAIGN.installed(gameDirectory) && Dlc.levels(this).isNotEmpty()
        packLevelsButton.visibility = if (packLevels) android.view.View.VISIBLE else android.view.View.GONE
        sizeLeftColumn()

        val ready = if (Setup.guided) refreshGuided() else refreshOneTitle(installed)
        directLaunchSwitch.visibility = if (ready) android.view.View.VISIBLE else android.view.View.GONE
        // Before the direct launch: it can stop short of a run (the bots
        // match's map list, the driver's gate) and leave this screen showing.
        applyDriverChoice()
        footer.text = getString(
            R.string.footer, device(), currentDriverName(),
            BuildConfig.BUILD_SHA, BuildConfig.BUILD_STAMP,
        )
        if (ready && prefs.autoLaunch && !hasAutoLaunched) {
            hasAutoLaunched = true
            // The title played last, while its files are still there.
            val last = RunRequest.read(this).title
            startGame(if (last.installed(gameDirectory)) last else firstTitle)
            return
        }
        // Direct launch is for the app's start. A launcher that started
        // without the game sends the player through the setup, whose last
        // screen starts the game: coming back here from that run is a Quit,
        // and must not start the game a second time.
        if (!ready) hasAutoLaunched = true
    }

    /**
     * The launcher of an app with the whole game: Play, a line that says it
     * is ready, and what there is to play and to add; or, until the game is
     * set up, the guided setup on the large button and nothing a game is
     * needed for. A new player is taken into the setup once for each start
     * of the launcher, with nothing to find first. True when the game can
     * be played.
     */
    private fun refreshGuided(): Boolean {
        val step = Setup.step(this)
        val ready = step == Setup.Step.DLC || step == Setup.Step.DONE
        // Hidden, not gone: the large button keeps its size.
        val shown = if (ready) android.view.View.VISIBLE else android.view.View.INVISIBLE
        groupPlay.visibility = shown
        groupExtras.visibility = shown
        if (ready) {
            // Set up before this version, or by the setup just left: its
            // step for the map packs is a first setup's (Prefs.setupFinished).
            if (!prefs.setupFinished) prefs.setupFinished = true
            play.isEnabled = true
            largeButton("▶  " + getString(R.string.play_large), getString(R.string.title_campaign))
            status.text = getString(R.string.status_ready)
            return true
        }
        showSetup(step)
        // Asked for once for each launcher; it is opened (setupOpened, kept across a recreation) when the graphics check lets it.
        if (!prefs.setupFinished && !setupOpened && !setupRequested) {
            setupRequested = true
            openSetup()
        }
        return false
    }

    /**
     * The left column's heights. Its groups show two to five entries by the
     * game and what the player has added; shared out by fixed weights, two
     * entries stood as far apart as four. Each entry gets one row, a row
     * being about the height of an entry of the right column; of the rows
     * left over the large button takes the first and the rest stand as
     * space under each group.
     */
    private fun sizeLeftColumn() {
        fun rows(group: android.view.ViewGroup) = (0 until group.childCount).count {
            val child = group.getChildAt(it)
            child is Button && child.visibility == android.view.View.VISIBLE
        }
        fun weigh(view: android.view.View, rows: Float) {
            val params = view.layoutParams as android.widget.LinearLayout.LayoutParams
            if (params.weight == rows) return
            params.weight = rows
            view.layoutParams = params
        }
        // A group's heading is in its height: under half a row, on both phones.
        fun group(rows: Int): Float = if (rows == 0) 0f else rows + HEADING_ROWS
        val playRows = rows(groupPlay)
        val extraRows = rows(groupExtras)
        val spare = (ENTRY_ROWS - playRows - extraRows).coerceAtLeast(0).toFloat()
        val gap = (spare - 1f).coerceAtLeast(0f) / 2f
        weigh(play, PLAY_ROWS + spare.coerceAtMost(1f))
        weigh(groupPlay, group(playRows))
        weigh(findViewById(R.id.gap_groups), gap)
        weigh(groupExtras, group(extraRows))
        weigh(findViewById(R.id.gap_switch), gap)
    }

    /**
     * The launcher of an app of one title (the older apps, and title update
     * 6's): Play, or the install screen until the game's files are there.
     * True when the game can be played.
     */
    private fun refreshOneTitle(installed: Boolean): Boolean {
        // A disc to install from is looked for only while the game is not
        // installed. The one the build screen took the executables from
        // comes first: it is known to be this game's.
        detectedImage = if (installed) null else chosenImage() ?: findDisc()?.absolutePath
        val lost = Setup.lostDisc(this)
        play.isEnabled = lost == null
        play.text = getString(if (installed) R.string.play_large else R.string.install_game)
        status.text = when {
            !installed -> getString(R.string.status_setup_disc)
            lost != null -> getString(R.string.status_disc_lost, DiscImage.label(this, lost).substringAfterLast('/'))
            else -> getString(R.string.status_ready_one)
        }
        return installed && lost == null
    }

    /** The install screen of an app of one title, from the disc image found on the device when there is one. */
    private fun install(title: Title) = afterGraphicsCheck {
        startActivity(
            Intent(this, InstallActivity::class.java).apply {
                putExtra(InstallActivity.EXTRA_TITLE, title.name)
                detectedImage?.let { putExtra(InstallActivity.EXTRA_INITIAL_PATH, it) }
                putExtra(InstallActivity.EXTRA_AUTO_START, detectedImage != null)
            },
        )
    }

    /**
     * Looks for the disc images an app of one title could install from,
     * while its game is not installed, off the main thread: it lists
     * folders down the storage. What it finds is shown when it ends. The
     * apps with the whole game look for theirs in the guided setup
     * (SetupActivity).
     */
    private fun searchDiscs() {
        if (Setup.guided || firstTitle.installed(prefs.gameDirectory) || searching) return
        searching = true
        thread(name = "disc-search", isDaemon = true) {
            val found = DiscImage.search(this)
            runOnUiThread {
                searching = false
                searched = found
                if (!isFinishing && !isDestroyed) refresh()
            }
        }
    }

    /** The image chosen on the build screen, while it can still be read. */
    private fun chosenImage(): String? {
        val image = prefs.chosenImage
        if (image.isEmpty()) return null
        val source = DiscImage.source(this, image) ?: return null
        DiscImage.close(source)
        return image
    }

    /** A disc image where players usually leave one, or null: for an app of one title (the others have the guided setup). */
    private fun findDisc(): File? {
        // MW2's multiplayer needs the FULL disc: mw2_campaign_lean.iso pruned
        // the multiplayer fastfiles to save 2.7 GB, so it can never satisfy
        // a multiplayer install. SP accepts either, preferring lean.
        // (TU6 installs from the same disc; the update applies after.)
        val isMp = Title.MULTIPLAYER.carried
        val candidateIsos = if (Title.isMw3) {
            listOf(
                File("/sdcard/Download/mw3.iso"),
                File("/sdcard/Download/Call of Duty - Modern Warfare 3.iso"),
                File("/sdcard/Download/Call of Duty - Modern Warfare 3 (USA, Europe).iso"),
                File(getExternalFilesDir(null) ?: filesDir, "mw3.iso"),
            )
        } else if (isMp) {
            listOf(
                File("/sdcard/Download/mw2.iso"),
                File("/sdcard/Download/Call of Duty - Modern Warfare 2 (USA, Europe).iso"),
                File(getExternalFilesDir(null) ?: filesDir, "mw2.iso"),
                // Lean last: detected but installer will report missing MP zones.
                File("/sdcard/Download/mw2_campaign_lean.iso"),
            )
        } else {
            listOf(
                File("/sdcard/Download/mw2_campaign_lean.iso"),
                File("/sdcard/Download/mw2.iso"),
                File("/sdcard/Download/Call of Duty - Modern Warfare 2 (USA, Europe).iso"),
                File(getExternalFilesDir(null) ?: filesDir, "mw2_campaign_lean.iso"),
                File(getExternalFilesDir(null) ?: filesDir, "mw2.iso")
            )
        }
        // Any other image of this game on the device or a memory card,
        // under whatever name and in whatever folder (DiscImage.search).
        val anyImage = searched?.games?.firstOrNull {
            // Lean ISO has no MP zones; don't offer it as fallback for MP.
            !isMp || !it.name.contains("lean", ignoreCase = true)
        }

        return candidateIsos.firstOrNull { it.exists() && it.length() > DiscImage.SMALLEST } ?: anyImage
    }

    /**
     * Starts a title, or what has to come first: the guided setup, or in an
     * app of one title the install, from the disc image found on the phone
     * when there is one.
     */
    private fun launch(title: Title) {
        val installed = title.installed(prefs.gameDirectory) && !Title.installDiscMissing(prefs.gameDirectory, prefs.installDiscImage)
        when {
            // Black Ops III is no game until its title update is here and its
            // game code built from it: the guided setup has those steps.
            installed && TitleUpdate.required && !Setup.complete(this) -> openSetup()
            installed -> startGame(title)
            Setup.guided -> openSetup()
            else -> install(title)
        }
    }

    private fun device(): String {
        val vkVersion = packageManager.systemAvailableFeatures
            .firstOrNull { it.name == "android.hardware.vulkan.version" }?.version ?: 0
        val vkMajor = vkVersion shr 22
        val vkMinor = (vkVersion shr 12) and 0x3ff
        val vkStr = if (vkVersion > 0) "Vulkan $vkMajor.$vkMinor" else "No Vulkan"
        return "${android.os.Build.MANUFACTURER} ${android.os.Build.MODEL} ($vkStr), " +
            "Android ${android.os.Build.VERSION.RELEASE}"
    }

    /** A native call that must not take the launcher with it if it fails. */
    private fun <T> safely(fallback: T, call: () -> T): T = try {
        call()
    } catch (_: Throwable) {
        fallback
    }

    private fun applyDriverChoice() {
        val directory = prefs.driverDirectory
        val library = prefs.driverLibrary
        if (directory.isNotEmpty() && library.isNotEmpty() && File(directory, library).exists()) {
            safely(Unit) { NativeBridge.nativeSelectDriver(directory, library) }
        } else {
            // A driver that was deleted from underneath the setting.
            if (directory.isNotEmpty()) {
                prefs.driverDirectory = ""
                prefs.driverLibrary = ""
            }
            safely(Unit) { NativeBridge.nativeSelectDriver("", "") }
        }
    }

    private fun currentDriverName(): String {
        val directory = prefs.driverDirectory
        if (directory.isEmpty()) return getString(R.string.driver_system)
        return File(directory).name
    }

    /**
     * Black Ops' and World at War's Zombies entry: the disc's levels of the campaign's executable and, for World at
     * War with its title update in use, the packs' (they are for that version, docs/dlc.md).
     */
    private fun pickZombies() {
        val packs = if (Title.isWaw && TitleUpdate.inUse) Dlc.levels(this) else emptyList()
        val levels = if (Title.isWaw) listOf(Dlc.Level("nazi_zombie_prototype", "Nacht der Untoten")) + packs
        else listOf(Dlc.Level("zombie_theater", "Kino der Toten"), Dlc.Level("zombie_pentagon", "\"Five\""), Dlc.Level("zombietron", "Dead Ops Arcade"))
        if (levels.size == 1) return startGame(Title.CAMPAIGN, level = levels[0].level)
        PadScreens.dialog(this)
            .setTitle(R.string.entry_zombies)
            .setItems(levels.map { it.name }.toTypedArray()) { _, which -> startGame(Title.CAMPAIGN, level = levels[which].level) }
            .setNegativeButton(R.string.cancel, null)
            .show()
    }

    /**
     * Ghosts' Extinction and Squads entry. What the campaign's main menu
     * leaves for the multiplayer's executable: 1000 bytes, version 10 in the
     * first word, the first controller in byte 905 and a 1 in byte 981 for
     * Extinction or in byte 982 for Squads (docs/GHOSTS-BRINGUP.md).
     */
    private fun pickMode() {
        val modes = listOf("Extinction" to 981, "Squads" to 982)
        PadScreens.dialog(this)
            .setTitle(R.string.entry_zombies)
            .setItems(modes.map { it.first }.toTypedArray()) { _, which ->
                val data = ByteArray(1000).also { it[3] = 10; it[905] = 4; it[modes[which].second] = 1 }
                startGame(Title.MULTIPLAYER, data.joinToString("") { "%02x".format(it) })
            }
            .setNegativeButton(R.string.cancel, null)
            .show()
    }

    private fun startGame(title: Title, launchData: String = "", level: String = "") {
        if (!nativeReady) return
        // Every way into a run comes through here: without the title's game
        // code, or with code this version of the app does not take
        // (GameLibrary.kt), one only ends in "The game could not start",
        // and the entries under Play are not replaced as Play is.
        if (!GameLibrary.ready(this, title) || !GameLibrary.current(this, title)) {
            showDetail(getString(R.string.cannot_start), getString(R.string.cannot_start_build))
            return
        }
        // The app's own test of the driver in use failed: said before the run,
        // not after a black screen (DriverGate).
        if (gateOnDriver { startGame(title, launchData, level) }) return
        // Black Ops' and Black Ops II's bots are a match the runtime starts as
        // soon as the multiplayer does, before its menus can be used: the
        // player picks its map first, or backs out (BotsMap, bo1-recomp#7).
        if (BotsMap.asks(RunRequest(title, launchData, level), prefs.botCount)) {
            BotsMap.pick(this, { map -> startGame(title, launchData, map) })
            return
        }
        // A second controller means a second player can join (split-screen
        // Spec Ops / multiplayer); the touch controls and the first controller
        // are both player one. Warn once: two viewports cost frames and heat.
        if (warnsOfSplitScreen(title, level, prefs.seenPadWarning) { physicalPadCount() }) {
            showSplitscreenWarning(title, launchData, level)
            return
        }
        GameActivity.start(this, title, launchData, level)
    }

    private fun showDetail(title: String, text: String) {
        detailTitle.text = title
        detailText.text = text
        detailScroll.scrollTo(0, 0)
        detailIsPlay = false
    }

    /** What the Play card says: the game that is installed, or what the status says is in the way. */
    private fun playDetail(): String {
        val gameDirectory = prefs.gameDirectory
        return if (firstTitle.installed(gameDirectory)) {
            getString(R.string.play_installed, withUpdate(discVersion).lowercase(), gameDirectory)
        } else {
            status.text.toString()
        }
    }

    /** An app of the multiplayer alone (cod.modern.warfare2.mp, .mp.tu6, com.mw3.recomp.mp). */
    private fun isMp(): Boolean = firstTitle == Title.MULTIPLAYER

    /** cod.modern.warfare2.sp.tu6 / .mp.tu6 run title update 6. */
    private fun isTu6(): Boolean = packageName.endsWith(".tu6")

    /** The other flavor's package, or null when it is not installed. */
    private fun otherApp(): Pair<String, String>? {
        // Same game and version on both ends: TU6 cross-launches the TU6
        // sibling, and MW3's multiplayer test copy the game itself.
        val pkg = if (Title.isMw3) {
            "com.mw3.recomp"
        } else {
            // MW2's own package with the other title's suffix
            // (build.gradle.kts: cod.modern.warfare2.sp / .mp, then .tu6).
            packageName.removeSuffix(".tu6").substringBeforeLast('.') +
                (if (isMp()) ".sp" else ".mp") + if (isTu6()) ".tu6" else ""
        }
        val label = getString(
            R.string.launch_other,
            getString(if (isMp()) R.string.other_name_campaign else R.string.other_name_multiplayer),
        )
        return try {
            packageManager.getLaunchIntentForPackage(pkg) ?: return null
            pkg to label
        } catch (_: Throwable) {
            null
        }
    }

    /**
     * The second entry: the multiplayer in the app that carries both titles,
     * else the game's other app when that is installed.
     */
    private fun refreshSecondEntry() {
        if (secondTitle != null) {
            secondButton.visibility = android.view.View.VISIBLE
            secondButton.text = getString(R.string.title_multiplayer)
            return
        }
        val other = otherApp()
        if (other == null) {
            secondButton.visibility = android.view.View.GONE
        } else {
            secondButton.visibility = android.view.View.VISIBLE
            secondButton.text = other.second
        }
    }

    /** The Bots entry says what is set, so it is read without opening anything. */
    private fun refreshBotsEntry() {
        if (!Title.hasBots) return
        botsButton.visibility = android.view.View.VISIBLE
        val count = prefs.botCount
        botsButton.text = if (count == 0) getString(R.string.entry_bots_off)
        else getString(
            R.string.entry_bots, count,
            resources.getStringArray(R.array.bot_skills)[prefs.botSkill].uppercase(),
        )
    }

    /**
     * What the Bots entry says under its title. Modern Warfare 2 adds what a Split Screen match holds: run on a
     * Retroid Pocket Flip 2, eleven bots asked for, three joined there and eleven from System Link (C0628). The
     * other titles were not tried, so they do not say it.
     */
    private fun botsDetail(): String =
        if (Title.isMw2) getString(R.string.bots_detail) + " " + getString(R.string.bots_detail_split)
        else getString(R.string.bots_detail)

    /**
     * The bots of the matches this device hosts, set where a match is started
     * from: the same three settings as the Multiplayer tab of Settings, which
     * has the rest.
     */
    private fun showBots() {
        val view = layoutInflater.inflate(R.layout.dialog_bots, null)
        view.findViewById<TextView>(R.id.bots_detail).text = botsDetail()
        val countLabel: TextView = view.findViewById(R.id.bot_count_label)
        val count: android.widget.SeekBar = view.findViewById(R.id.bot_count)
        val skillLabel: TextView = view.findViewById(R.id.bot_skill_label)
        val skill: android.widget.SeekBar = view.findViewById(R.id.bot_skill)
        val against: androidx.appcompat.widget.SwitchCompat = view.findViewById(R.id.bots_against_players)
        val skills = resources.getStringArray(R.array.bot_skills)
        fun countText(value: Int) =
            if (value == 0) getString(R.string.bot_count_none) else getString(R.string.bot_count, value)

        count.max = Prefs.MAX_BOTS
        count.progress = prefs.botCount
        countLabel.text = countText(count.progress)
        skill.max = skills.size - 1
        skill.progress = prefs.botSkill
        skillLabel.text = getString(R.string.bot_skill, skills[skill.progress])
        against.isChecked = prefs.botsAgainstPlayers
        val changed = object : android.widget.SeekBar.OnSeekBarChangeListener {
            override fun onProgressChanged(bar: android.widget.SeekBar, value: Int, fromUser: Boolean) {
                if (bar === count) {
                    countLabel.text = countText(value)
                    if (fromUser) prefs.botCount = value
                } else {
                    skillLabel.text = getString(R.string.bot_skill, skills[value])
                    if (fromUser) prefs.botSkill = value
                }
                refreshBotsEntry()
            }
            override fun onStartTrackingTouch(bar: android.widget.SeekBar) = Unit
            override fun onStopTrackingTouch(bar: android.widget.SeekBar) = Unit
        }
        count.setOnSeekBarChangeListener(changed)
        skill.setOnSeekBarChangeListener(changed)
        against.setOnCheckedChangeListener { _, on -> prefs.botsAgainstPlayers = on }

        if (Title.hasBotClasses) {
            view.findViewById<android.view.View>(R.id.bot_class_group).visibility = android.view.View.VISIBLE
            val classLabel: TextView = view.findViewById(R.id.bot_class_label)
            val classBar: android.widget.SeekBar = view.findViewById(R.id.bot_class)
            val stops = BotClassPool.stops(Title.isMw2)
            val mw2Names = resources.getStringArray(R.array.bot_classes_mw2)
            fun classText(place: Int): String {
                val code = stops[place]
                val name = when (code) {
                    BotClassPool.NO_RIOT_SHIELD -> getString(R.string.bot_class_no_shield)
                    BotClassPool.ALL -> getString(R.string.bot_class_all)
                    else -> {
                        val number = code.toIntOrNull() ?: 1
                        if (Title.isMw2 && number in 1..mw2Names.size) "$number · ${mw2Names[number - 1]}"
                        else getString(R.string.bot_class_number, number)
                    }
                }
                return getString(R.string.bot_class, name)
            }
            classBar.max = stops.size - 1
            classBar.progress = BotClassPool.place(prefs.botClass, Title.isMw2)
            classLabel.text = classText(classBar.progress)
            classBar.setOnSeekBarChangeListener(object : android.widget.SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(bar: android.widget.SeekBar, value: Int, fromUser: Boolean) {
                    classLabel.text = classText(value)
                    if (fromUser) prefs.botClass = stops[value]
                }
                override fun onStartTrackingTouch(bar: android.widget.SeekBar) = Unit
                override fun onStopTrackingTouch(bar: android.widget.SeekBar) = Unit
            })
        }

        PadScreens.dialog(this)
            .setTitle(R.string.bots_title)
            .setView(view)
            .setPositiveButton(R.string.done, null)
            .setNeutralButton(R.string.bots_more) { _, _ ->
                startActivity(
                    Intent(this, SettingsActivity::class.java).apply {
                        putExtra(SettingsActivity.EXTRA_TAB, SettingsActivity.TAB_MULTIPLAYER)
                    },
                )
            }
            .show()
    }

    private fun launchOtherApp() {
        val other = otherApp()
        if (other == null) {
            showDetail(
                getString(R.string.play),
                getString(
                    R.string.other_missing,
                    getString(
                        if (isMp()) R.string.other_name_campaign
                        else R.string.other_name_multiplayer,
                    ),
                ),
            )
            return
        }
        showDetail(other.second, "")
        try {
            startActivity(packageManager.getLaunchIntentForPackage(other.first))
        } catch (_: Throwable) {
        }
    }

    /**
     * Physical controllers. A handheld's own pad counts too: the Retroid
     * Pocket's is wired over USB inside the case and Android reports it as
     * external, so it cannot be told from a plugged-in one.
     */
    private fun physicalPadCount(): Int {
        var count = 0
        for (id in InputDevice.getDeviceIds()) {
            val device = InputDevice.getDevice(id) ?: continue
            if (device.isVirtual) continue
            val sources = device.sources
            if (sources and InputDevice.SOURCE_GAMEPAD == InputDevice.SOURCE_GAMEPAD ||
                sources and InputDevice.SOURCE_JOYSTICK == InputDevice.SOURCE_JOYSTICK) {
                count++
            }
        }
        return count
    }

    private fun showSplitscreenWarning(title: Title, launchData: String, level: String) {
        PadScreens.dialog(this)
            .setTitle(R.string.splitscreen_title)
            .setMessage(R.string.splitscreen_warning)
            .setPositiveButton(R.string.play_anyway) { _, _ -> GameActivity.start(this, title, launchData, level) }
            .setNegativeButton(R.string.cancel, null)
            .setNeutralButton(R.string.dont_show_again) { _, _ ->
                prefs.seenPadWarning = true
                GameActivity.start(this, title, launchData, level)
            }
            .show()
    }

    private var selectedEntry: Button? = null

    /** The PC launcher's black-bar highlight on the chosen entry. */
    private fun select(entry: Button) {
        selectedEntry?.setBackgroundColor(android.graphics.Color.TRANSPARENT)
        selectedEntry?.setTextColor(0xFFE8EAED.toInt())
        selectedEntry = entry
        entry.setBackgroundResource(R.drawable.bg_entry_selected)
        entry.setTextColor(0xFF101828.toInt())
    }

    /** TU-aware asset match: TU0 never takes a TU6 APK and vice versa.
     * Unmarked (pre-TU) assets match TU0 only, the version they were. */
    private fun assetMatches(asset: String, wantTitle: String, wantTu: String): Boolean {
        if (!asset.contains(wantTitle, ignoreCase = true)) return false
        val hasTu6 = asset.contains("tu6", ignoreCase = true)
        return if (wantTu == "tu6") hasTu6 else !hasTu6
    }

    /** A newer published APK, if there is one: silent when offline. */
    private fun checkForUpdates(manual: Boolean = false) {
        // A title with no published builds has nothing to compare against.
        if (BuildConfig.UPDATE_REPO.isEmpty()) return
        thread(name = "update-check", isDaemon = true) {
            var offered = false
            // The release list was fetched and read to its end (UpdateCheck).
            var answered = false
            try {
                val list = BuildConfig.UPDATE_API.ifEmpty {
                    "https://api.github.com/repos/${BuildConfig.UPDATE_REPO}/releases?per_page=10"
                }
                val connection = (URL(list)
                    .openConnection() as HttpURLConnection).apply {
                    connectTimeout = 15000
                    readTimeout = 15000
                    setRequestProperty("Accept", "application/vnd.github+json")
                }
                if (connection.responseCode == 200) {
                    val releases = JSONArray(connection.inputStream.bufferedReader().readText())
                    // Where the project's relay is, as the newest notes that
                    // say so give it (ReleaseNotes.relayAddress): the runtime
                    // tries it when the address this network's resolver gives
                    // does not answer. Nothing more is asked of anyone for it.
                    (0 until releases.length()).map { releases.getJSONObject(it) }
                        .filterNot { it.optBoolean("draft") }
                        .firstNotNullOfOrNull { ReleaseNotes.relayAddress(it.optString("body")) }
                        ?.let { prefs.relayKnownAddress = it }
                    // The asset's name says which app it is: the one app of
                    // each game is <game>-recomp-<tag>.apk.
                    val wantTitle = when {
                        Title.isMw3 -> "mw3"
                        Title.isBo3 -> "bo3-recomp"
                        Title.isCod4 -> "cod4-recomp"
                        Title.isGhosts -> "ghosts-recomp"
                        Title.isAw -> "aw-recomp"
                        Title.isWaw -> "waw-recomp"
                        Title.isBo2 -> "bo2-recomp"
                        Title.isBo1 -> "bo1-recomp"
                        Title.both -> "mw2-recomp"
                        isMp() -> "multiplayer"
                        else -> "campaign"
                    }
                    val wantTu = if (isTu6()) "tu6" else "tu0"
                    for (i in 0 until releases.length()) {
                        val release = releases.getJSONObject(i)
                        if (release.optBoolean("draft")) continue
                        val assets = release.optJSONArray("assets") ?: continue
                        val matches = (0 until assets.length()).any {
                            assetMatches(assets.getJSONObject(it).optString("name"), wantTitle, wantTu)
                        }
                        if (!matches) continue
                        val tag = release.optString("tag_name")
                        // What Android will compare: the number the release's
                        // notes give, or the one its tag stands for.
                        val code = Regex("APK versionCode:\\s*(\\d+)")
                            .find(release.optString("body"))?.groupValues?.get(1)?.toIntOrNull()
                            ?: versionCodeOfTag(tag)
                        val installed = installedVersionCode()
                        // Newest matching release only: older ones stay buried. One that is being fetched already
                        // is not offered again by itself (a launcher made again once the permission was given).
                        if (UpdateOffer.offers(code, installed, tag, prefs.seenUpdateTag, prefs.pendingUpdate?.code, manual)) {
                            val page = release.optString("html_url")
                            val apk = (0 until assets.length())
                                .map { assets.getJSONObject(it) }
                                .firstOrNull {
                                    it.optString("name").endsWith(".apk", ignoreCase = true) &&
                                        assetMatches(it.optString("name"), wantTitle, wantTu)
                                }
                            val apkUrl = apk?.optString("browser_download_url") ?: ""
                            val size = apk?.optLong("size", 0L) ?: 0L
                            val notes = release.optString("body")
                            offered = true
                            runOnUiThread { whenGraphicsSettled { showUpdateDialog(tag, page, apkUrl, notes, installed, code, size) } }
                        }
                        break
                    }
                    answered = true
                }
            } catch (_: Throwable) {
            }
            val said = when (UpdateCheck.said(manual, offered, answered)) {
                UpdateCheck.Said.UP_TO_DATE -> R.string.up_to_date
                UpdateCheck.Said.NOT_REACHED -> R.string.update_check_failed
                UpdateCheck.Said.NOTHING -> null
            }
            if (said != null) {
                runOnUiThread {
                    PadScreens.dialog(this)
                        .setMessage(said)
                        .setPositiveButton(R.string.close, null)
                        .show()
                }
            }
        }
    }

    private fun showUpdateDialog(tag: String, page: String, apkUrl: String, notes: String, installed: Int, code: Int, size: Long) {
        val body = TextView(this)
        body.setPadding(32, 8, 32, 8)
        body.textSize = 12f
        body.setLineSpacing(0f, 1.15f)
        body.text = android.text.SpannableStringBuilder(getString(R.string.update_message, installed, code))
            .append("\n\n")
            .append(ReleaseNotes.styled(notes, resources.displayMetrics.density))
        val scroll = ScrollView(this)
        scroll.addView(body)
        PadScreens.dialog(this)
            .setTitle(getString(R.string.update_title, tag))
            .setView(scroll)
            .setPositiveButton(R.string.update_download) { _, _ ->
                if (apkUrl.isNotEmpty()) downloadAndInstall(UpdateInstall.Request(apkUrl, code, size))
                else openPage(page)
            }
            .setNeutralButton(R.string.skip_version) { _, _ -> prefs.seenUpdateTag = tag }
            .setNegativeButton(R.string.cancel, null)
            .show()
    }

    private fun openPage(page: String) {
        try {
            startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(page)))
        } catch (_: Throwable) {
        }
    }

    /** TU6 lives in separate PC archives; Android stays TU0 (future work, not started). */
    private fun openReleasesPage() {
        if (BuildConfig.UPDATE_REPO.isEmpty()) return
        openPage("https://github.com/${BuildConfig.UPDATE_REPO}/releases")
    }

    /** The version code of this app as installed: what Android compares an update with. */
    private fun installedVersionCode(): Int = packageManager.getPackageInfo(packageName, 0).let {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) it.longVersionCode.toInt() else it.versionCode
    }

    private fun downloadAndInstall(request: UpdateInstall.Request) {
        if (!packageManager.canRequestPackageInstalls()) {
            // The system sends the player to allow installs from this app. On Android 11 allowing it ends this
            // process, and what it kept in a variable with it: the request is kept with the preferences, and the
            // download is asked for when the launcher is back in front (resumeUpdate), or the player is told that
            // it was not allowed.
            prefs.pendingUpdate = request
            try {
                startActivity(
                    Intent(
                        android.provider.Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                        Uri.parse("package:$packageName"),
                    )
                )
            } catch (_: Throwable) {
                prefs.pendingUpdate = null
            }
            return
        }
        startUpdateDownload(request)
    }

    private fun startUpdateDownload(request: UpdateInstall.Request) {
        try {
            val manager = getSystemService(DOWNLOAD_SERVICE) as DownloadManager
            val download = DownloadManager.Request(Uri.parse(request.url))
                .setTitle(getString(R.string.game_title))
                .setDescription(getString(R.string.update_download_description))
                .setNotificationVisibility(DownloadManager.Request.VISIBILITY_VISIBLE_NOTIFY_COMPLETED)
                .setDestinationInExternalPublicDir(
                    Environment.DIRECTORY_DOWNLOADS,
                    if (Title.isMw3) "mw3-update.apk" else "mw2-update.apk",
                )
                .setAllowedOverMetered(true)
            prefs.pendingUpdate = request.copy(downloadId = manager.enqueue(download))
            Toast.makeText(this, R.string.update_downloading, Toast.LENGTH_SHORT).show()
        } catch (_: Throwable) {
            prefs.pendingUpdate = null
            openReleasesPage()
        }
    }

    /** The launcher is in front and the download of [request] finished: it goes to the installer if it is the size the release says. */
    private fun installDownloadedApk(request: UpdateInstall.Request) {
        try {
            val manager = getSystemService(DOWNLOAD_SERVICE) as DownloadManager
            val uri = manager.getUriForDownloadedFile(request.downloadId) ?: throw java.io.IOException("the download failed")
            val size = UpdateInstall.fileSize(this, uri)
            if (size < 0) throw java.io.IOException("the download cannot be opened")
            if (!UpdateInstall.sizeMatches(request.size, size)) {
                android.util.Log.w(
                    "update",
                    "the download is $size bytes and the release says ${request.size}: not handed to the installer",
                )
                UpdateInstall.discard(this, request.downloadId)
                prefs.pendingUpdate = null
                updateIncompleteDialog(size, request.size)
                return
            }
            try {
                // The installer's own action: ACTION_VIEW on a package archive is answered by every file manager
                // and archive viewer too, and the player was asked which of them to open it with.
                startActivity(UpdateInstall.installIntent(uri))
            } catch (_: android.content.ActivityNotFoundException) {
                // A system with no activity for it: the older way.
                startActivity(UpdateInstall.viewIntent(uri))
            }
            android.util.Log.i("update", "the installer was opened on the update (version code ${request.code}, $size bytes)")
            prefs.pendingUpdate = null
        } catch (_: Throwable) {
            prefs.pendingUpdate = null
            updateFailedDialog()
        }
    }

    private fun updateFailedDialog() {
        PadScreens.dialog(this)
            .setMessage(R.string.update_failed)
            .setPositiveButton(R.string.open_page) { _, _ -> openReleasesPage() }
            .setNegativeButton(R.string.cancel, null)
            .show()
    }

    private fun updateIncompleteDialog(size: Long, expected: Long) {
        PadScreens.dialog(this)
            .setMessage(getString(R.string.update_incomplete, size, expected))
            .setPositiveButton(R.string.open_page) { _, _ -> openReleasesPage() }
            .setNegativeButton(R.string.cancel, null)
            .show()
    }

    private fun updatePermissionDialog() {
        PadScreens.dialog(this)
            .setMessage(R.string.update_permission_denied)
            .setPositiveButton(R.string.open_page) { _, _ -> openReleasesPage() }
            .setNegativeButton(R.string.cancel, null)
            .show()
    }

    /**
     * The launcher is in front, and an update was asked for: what became of it while the launcher's process was gone
     * or the player was away is dealt with here (UpdateInstall). A request still waiting for the permission to
     * install is turned into a download if it was given, and into a word to the player if it was not. A download that
     * finished goes to the installer; one that failed is told; one still on its way is left to the receiver, which a
     * new process has listening again from onCreate on.
     */
    private fun resumeUpdate() {
        val request = prefs.pendingUpdate ?: return
        val installed = installedVersionCode()
        if (UpdateInstall.isInstalled(request, installed)) {
            // The player updated another way (the system's own "Download complete" notice, say).
            if (request.downloadId >= 0) UpdateInstall.discard(this, request.downloadId)
            prefs.pendingUpdate = null
            return
        }
        if (request.downloadId < 0) {
            prefs.pendingUpdate = null
            if (packageManager.canRequestPackageInstalls()) startUpdateDownload(request) else updatePermissionDialog()
            return
        }
        val state = UpdateInstall.query(this, request.downloadId)
        when (UpdateInstall.resume(request, installed, state?.first)) {
            UpdateInstall.Outcome.INSTALL -> installDownloadedApk(request)
            UpdateInstall.Outcome.WAIT -> Unit
            UpdateInstall.Outcome.FAILED -> {
                android.util.Log.w("update", "the update's download ${request.downloadId} failed (reason ${state?.second})")
                prefs.pendingUpdate = null
                updateFailedDialog()
            }
            UpdateInstall.Outcome.GONE, UpdateInstall.Outcome.INSTALLED -> prefs.pendingUpdate = null
        }
    }

    private fun showLastCrash(crash: String) {
        PadScreens.dialog(this)
            .setTitle(R.string.last_crash)
            .setMessage(crash.take(4000))
            .setPositiveButton(R.string.close) { _, _ -> Trail.forgetCrash(this) }
            .setNeutralButton(R.string.share) { _, _ -> LogShare.share(this, crash) }
            .show()
    }

    /**
     * The log screen: a summary of it, with the whole thing one button away
     * (LogSummary says what is kept and what is only counted). Share sends the
     * whole log, because that is what a bug report needs.
     */
    private fun showLog() {
        val session = if (nativeReady) safely("") { NativeBridge.nativeLogTail() } else ""
        val renderer = if (nativeReady) safely("") { NativeBridge.nativeRendererInfo() } else ""
        showLogText(LogSummary.build(this, renderer, session), 11f)
    }

    /** Everything, as it was, for when the summary is not enough. */
    private fun showWholeLog() {
        val session = if (nativeReady) safely("") { NativeBridge.nativeLogTail() } else ""
        showLogText(LogSummary.whole(this, session), 10f)
    }

    private fun showLogText(text: String, textSize: Float) {
        val body = TextView(this)
        body.setPadding(32, 24, 32, 24)
        body.textSize = textSize
        body.setTextIsSelectable(true)
        body.text = text
        val scroll = ScrollView(this)
        scroll.addView(body)
        PadScreens.dialog(this)
            .setTitle(R.string.view_log)
            .setView(scroll)
            .setPositiveButton(R.string.close, null)
            .setNegativeButton(R.string.log_everything) { _, _ -> showWholeLog() }
            .setNeutralButton(R.string.share) { _, _ -> LogShare.share(this, wholeLog()) }
            .show()
    }

    /** What Share sends, as a file (LogShare.kt): every log and crash file, not the summary. */
    private fun wholeLog(): String {
        val session = if (nativeReady) safely("") { NativeBridge.nativeLogTail() } else ""
        return LogSummary.whole(this, session)
    }

    companion object {
        private const val STATE_AUTO_LAUNCHED = "hasAutoLaunched"
        private const val STATE_SETUP_OPENED = "setupOpened"

        /** A mode change takes under a second on the devices seen; the notice waits this long for it. */
        private const val DISPLAY_SETTLE_MS = 1500L

        /** How often the launcher looks at a build of the game code that is under way. */
        private const val BUILD_TICK_MS = 2000L

        /** The large button's height, in rows of the left column's entries. */
        private const val PLAY_ROWS = 2.4f

        /** The entries the left column is laid out for; more than these and its rows are shorter. */
        private const val ENTRY_ROWS = 6

        /** A group's heading, in rows. */
        private const val HEADING_ROWS = 0.4f
    }
}

/** The end of a file, which is the part of a log anyone wants. */
fun File.readTextTail(bytes: Int): String = try {
    val length = length()
    if (length <= bytes) readText()
    else inputStream().use { stream ->
        stream.skip(length - bytes)
        stream.readBytes().toString(Charsets.UTF_8)
    }
} catch (_: Throwable) {
    ""
}

/**
 * The versionCode a release tag stands for: v1.2.3 is 10203, as the release
 * workflow builds it (.github/workflows/android-release.yml). 0 for a tag
 * that is not a version.
 */
fun versionCodeOfTag(tag: String): Int {
    val parts = Regex("^v?(\\d+)\\.(\\d+)\\.(\\d+)").find(tag)?.groupValues ?: return 0
    return parts[1].toInt() * 10000 + parts[2].toInt() * 100 + parts[3].toInt()
}

/**
 * Whether a run is started only after the one-time split-screen warning: not
 * turned off ([seen]), and two controllers or more ([pads], asked last). A
 * level of the campaign's (a map pack's, Dlc.levels) is started for one
 * player; a bots match on the map the player picked (BotsMap) is a
 * multiplayer one, which a second player can join.
 */
internal fun warnsOfSplitScreen(title: Title, level: String, seen: Boolean, pads: () -> Int): Boolean =
    (level.isEmpty() || title == Title.MULTIPLAYER) && !seen && pads() >= 2
