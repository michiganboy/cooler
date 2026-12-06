# Cooler

![Cooler on Omarchy](share/screenshot.png)

Cooler monitors CPU temperature and controls Corsair iCUE LINK hardware through OpenLinkHub 0.9.6. Click the temperature in the Omarchy top bar or open **Cooler** from Super+Space.

Select a channel by hub and channel number. Fan channels offer Quiet, Balanced, and Performance, backed by OpenLinkHub's Quiet, Normal, and Performance curves. The panel shows temperature and RPM when the selected channel reports them. RGB channels offer Off, Solid, and Rainbow. Use **LED colors** or L to set a solid hex color for the selected channel. The AIO LCD can show coolant, CPU or GPU temperature, combined readings, or a clock.

The Cooling tab includes a fixed fan duty and a curve with three adjustable CPU temperature points. The LCD tab uses the desktop file picker to send GIF, JPEG, WebP, or BMP files under 5 MB to the selected LCD channel. The app uses the local OpenLinkHub API for these operations.

The top bar reads Linux's CPU sensor every five seconds while visible. The app refreshes every four seconds while active. OpenLinkHub listens on loopback and manages the hardware independently of the app.

| Key | Action |
| --- | --- |
| Space | Refresh readings |
| C | Edit the selected fan’s curve |
| L | Open the LED color picker |
| ? | Show keyboard shortcuts |
| Q | Close the window |

## Build and install

Run `bin/test` for the offscreen suite and `cmake --install build --prefix ~/.local` to install the launcher entry. Copy `plugin/` to `~/.config/omarchy/plugins/james.cooler/` and run `omarchy bar put james.cooler --section right` to enable the widget on this desktop. The widget points at the Cooler binary in James's local install.

The launcher and CPU monitor work without OpenLinkHub. Hardware controls require the service. The optional `setup/install-openlinkhub` script takes the official 0.9.6 amd64 release tarball, pins its SHA-256 hash, and installs the upstream service with USB rules for the iCUE LINK hub and AIO LCD only.


## Remove the installation

Close Cooler and run `setup/uninstall` from the project as your desktop user. It removes the launcher files, the Cooler widget and its bar entry, and the system service, USB rule, and service account from this installation. It deletes the OpenLinkHub data in `/opt/OpenLinkHub`, including saved profiles and imported display images. It leaves this source checkout for you to keep or delete separately.

### Installation inventory on this desktop

| Location or registration | What it contains |
| --- | --- |
| `~/.local/bin/cooler` | Cooler executable, including its Qt UI and translations |
| `~/.local/share/applications/cooler.desktop` | Omarchy launcher entry |
| `~/.local/share/icons/hicolor/scalable/apps/cooler.svg` | Launcher icon |
| `~/.local/share/licenses/cooler/LICENSE` | App license |
| `~/.config/omarchy/plugins/james.cooler/` | Temperature widget, manifest, and three translation files |
| `~/.config/omarchy/shell.json` | The `james.cooler` entry under `bar.layout.right` |
| `~/.cache/cooler/` and `~/.cache/cooler_tests/` | Runtime and offscreen-test caches |
| `/opt/OpenLinkHub/` | Hardware service binaries, web assets, configuration, logs, saved fan and RGB profiles, and LCD images |
| `/etc/systemd/system/OpenLinkHub.service` | Hardware service unit |
| `/etc/systemd/system/multi-user.target.wants/OpenLinkHub.service` | Link that starts the service at boot |
| `/etc/udev/rules.d/99-cooler-openlinkhub.rules` | Permissions for Corsair USB IDs `1b1c:0c3f` and `1b1c:0c4e` |
| `openlinkhub` system user and group | Service identity recorded in the system account databases |
| `~/Work/cooler/` | Source checkout, local Git history, and CMake build output |

The uninstall script removes the installed files, caches, and service data. It leaves the checkout and shared system logs. A browser may retain history or site data for `http://127.0.0.1:27003` if you previously opened the dashboard. No Arch packages were installed for Cooler.
