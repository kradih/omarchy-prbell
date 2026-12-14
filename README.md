![PR Bell showing five sample review requests in the Omarchy tray panel](share/screenshot.png)

# PR Bell for Omarchy

PR Bell shows GitHub review requests, your open pull requests, and unread comments in the Omarchy system tray. Click the tray icon or press **Super + Space** and search for **PR Bell**. The panel opens in the upper-right corner of the active monitor without rearranging your windows.

| Tab | What it shows |
| --- | --- |
| To review | Open pull requests that still need your review, even after you read the notification. |
| My PRs | Pull requests you opened that are still open, including drafts. |
| Comments | Unread pull request and issue threads whose latest notification links to a comment or review. |

Click anywhere on a row to open its GitHub link in your default browser via `xdg-open`. The Comments tab shows one row per thread and links to the latest available comment. A pull request can appear in more than one tab. GitHub sometimes omits the comment link. Those threads stay out of the count, but you can still find them in your [GitHub inbox](https://github.com/notifications).

## Install

On Omarchy, install the build tools, Qt 6, LayerShellQt, D-Bus, GitHub CLI, and XDG utilities.

```sh
omarchy-pkg-add base-devel cmake dbus github-cli layer-shell-qt qt6-base qt6-declarative qt6-svg qt6-wayland wayland xdg-utils
```

Check the active github.com account with `gh auth status`. If needed, sign in with `gh auth login --hostname github.com`. The account needs access to notifications and the repositories you want to monitor.

From the project directory, build, test, and install the app for your user account.

```sh
bin/test
cmake --install build --prefix "$HOME/.local"
```

To start PR Bell in the tray at login, install the autostart entry and start it now.

```sh
sed "s|@CMAKE_INSTALL_PREFIX@|$HOME/.local|g" share/prbell-autostart.desktop.in > build/prbell-autostart.desktop
install -Dm644 build/prbell-autostart.desktop "$HOME/.config/autostart/prbell.desktop"
systemctl --user daemon-reload
systemctl --user start app-prbell@autostart.service
```

If the icon is hidden, hover over the tray arrow to reveal it. Click the arrow to pin PR Bell.

## Notifications and privacy

A colored dot indicates pending items. Hover over the icon for a breakdown. A red dot indicates a problem. PR Bell sends one summary at startup if anything is pending. After that, it groups new pull requests and comments into one notification per check. Desktop notifications show counts and omit repository names and titles.

Open **Settings** to mute notifications or change the polling interval. The default is **5 minutes**. You can choose any interval from 1 to 1,440 minutes. PR Bell respects the minimum interval requested by the [GitHub notifications API](https://docs.github.com/en/rest/activity/notifications). Refresh is disabled during that interval. If a check fails, PR Bell keeps the last successful results and retries automatically.

PR Bell uses read-only `gh api` requests. It never marks notifications as read. After you read a thread on GitHub, its status updates on the next check. GitHub CLI handles authentication. PR Bell keeps the lists in memory and saves preferences in `$XDG_CONFIG_HOME/prbell/preferences.ini`, which defaults to `~/.config/prbell/preferences.ini`.

## Shortcuts

| Keys | Action |
| --- | --- |
| 1 / 2 / 3 | Switch tabs |
| ↑ / ↓ | Select a row |
| Space or Enter | Open the selected item on GitHub |
| R | Refresh when available |
| S | Open settings |
| ? | Show or hide shortcuts |
| Esc | Close a dialog or hide the panel |
| Q | Quit PR Bell and stop polling |

On Hyprland, moving the pointer across the gap between the bar and the panel keeps the panel open. Click outside it, click the tray icon again, or open a link to hide it. Polling continues in the background. The selected tab stays active when you reopen the panel. Middle-click the tray icon to request a refresh.

## Development

PR Bell uses C++17 and Qt Quick. It follows the Omarchy theme and language. English is the default, with optional Arabic, Danish, and Spanish translations.

The panel uses the [Hyprland focus grab protocol](protocols/hyprland-focus-grab-v1.xml) to handle outside clicks. Access to the Wayland surface requires Qt private GUI headers. Rebuild PR Bell after a Qt upgrade.

Run `bin/test` to build and run the test suites offscreen. The tests use a simulated `gh` command, temporary directories, and a private D-Bus session. To preview the panel with sample data without contacting GitHub, run this command from the project directory.

```sh
PATH="$PWD/tests/fixtures:$PATH" omarchy agent look app --language en -- ./build/prbell
```

## License

[MIT](LICENSE). The [Wayland protocol definition](protocols/hyprland-focus-grab-v1.xml) includes its own license.
