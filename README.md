# Cooler

![Cooler wordmark](share/cooler-wordmark.svg)

![Cooler lighting tab on Omarchy](share/screenshots/lighting.png)

Cooler monitors CPU temperature and controls Corsair iCUE LINK hardware through a bundled hardware engine based on OpenLinkHub 0.9.6. Click the temperature in the Omarchy top bar or open **Cooler** from Super+Space.

Select a channel by hub and channel number. Fan channels offer Quiet, Balanced, and Performance, backed by OpenLinkHub's Quiet, Normal, and Performance curves. The panel shows temperature and RPM when the selected channel reports them. Lighting opens with **All lighting** selected. Apply a shared color or effect to all detected lighting, select **Hub · All lighting** for every RGB channel on one hub, or pick an individual channel listed under its hub. Choose a swatch, enter a hex code, or enter red, green, and blue values from 0 to 255. Choose **Theme accent** from the Effect menu to apply the current Omarchy accent. Cooler shows the effects supported by the selected hardware. The stacked hub preview shows the draft effect on the selected fans and uses live fan RPM for blade motion. Animated lighting previews approximate the effects rendered by the controller. The AIO LCD can show coolant, CPU or GPU temperature, combined readings, or a clock.

On a supported Sapphire NITRO+ Radeon RX 9070 XT, **Lighting → Apply to** also lists the GPU. Selecting the GPU previews the lighting on a drawing of the card’s side light strip. It offers solid color, theme accent, rainbow, runway, spectrum cycle, serial, Sapphire blue, off, and external lighting control. **All lighting** lists effects available on any selected device. Cooler shows how many selected channels support an effect when it applies to only some of them. Cooler communicates directly with the GPU’s Linux OEM I²C adapter using the Nitro Glow V3 protocol documented in [OpenRGB](https://gitlab.com/CalcProgrammer1/OpenRGB/-/merge_requests/2773). It uses your existing access to that adapter and adds no files, services, or permission rules for GPU lighting. Reset your GPU lighting before uninstalling if you want to undo a setting applied to the card.

Cooling opens with **All fans** selected and can apply a preset, fixed speed, or custom curve to all fans, all fans on one hub, or an individual fan. Below the curve and controls, stacked hub rows show each fan’s live RPM with a larger animated fan indicator. Blade speed changes with the RPM reading. Cooling plots the active curve when the selection shares one profile and shows live RPM or a speed range for a group. It includes a fixed fan duty and a curve with three adjustable CPU temperature points.

The **LCD** tab shows the display’s name. Use **Choose image** for a local GIF, JPEG, PNG, WebP, or BMP, or open **Add GIPHY GIF** to search by keyword and select a thumbnail. With a key saved, **Add GIPHY GIF** opens straight to search. On first use, choose **Open Settings** from that window, or click **Settings** below the temperatures. Choose **Get a key** to open the [GIPHY developer dashboard](https://developers.giphy.com/dashboard/), paste the key into the masked field, and choose **Save key**. GIF selections are saved automatically. Open **Saved GIFs** to preview, reopen, or delete them. **Apply to LCD** also saves your framing, and **Save GIF** lets you give the selection a name. Drag the image inside the circular preview to move it, and scroll or use the **Zoom** slider to resize it. **Apply to LCD** sends the 480 × 480 frame to the bundled controller. The image preview matches the crop on the LCD. Built-in readings and the clock have an illustrative preview. Cooler uses the system FFmpeg executable for framing, and the controller limits uploads to 5 MB.

The app and top bar show CPU, GPU, and coolant temperatures. Hover over the top-bar widget to see temperatures, pump RPM, and fan RPM by hub. The widget refreshes every five seconds while visible, and the app refreshes every four seconds while active. The Cooler hardware service manages the fans and LCD when the window is closed. Its API listens on loopback with the dashboard disabled.

| Key | Action |
| --- | --- |
| Space | Refresh readings |
| F | Open Cooling |
| C | Edit the selected fan’s curve |
| L | Open Lighting |
| D | Open LCD |
| S | Open Settings |
| G | Open GIPHY from the LCD tab |
| A | Generate a visual from the LCD tab |
| ? | Show keyboard shortcuts |
| Q | Close the window |

## Screenshots

![GPU lighting preview with the Sapphire card selected](share/screenshots/gpu-lighting.png)

![Cooling tab with the Balanced fan curve and live fan speeds](share/screenshots/cooling.png)

![LCD tab with a circular preview and a live CPU temperature overlay](share/screenshots/lcd.png)

![Settings with the GIPHY key field and uninstall button](share/screenshots/settings.png)

![Omarchy top-bar widget and its hover popup with temperatures, pump speed, and fan speeds by hub](share/screenshots/bar-tooltip.png)

## AI visuals

Open **LCD → Generate with AI** or press **A** on the LCD tab. Cooler reads the default agent from Omarchy at the start of each job. It supports headless commands for Codex, Claude Code, Pi, OpenCode, GitHub Copilot CLI, Cursor Agent, Grok Build, Gemini CLI, and Antigravity. Sign in and configure tools in the agent itself. Cooler uses a private temporary Bubblewrap workspace and copies only supported agent account and configuration files into it for the duration of a job. No provider key is saved by Cooler. The generated preview requires **Apply to LCD** before it is sent to the display.

Still images require an image-generation tool in the selected agent. **Match Omarchy theme** uses the active palette. **Use wallpaper textures as inspiration** sends sampled colors and textures from the active wallpaper for still-image requests. For a still image, choose a **Reading overlay** to combine the artwork with temperatures, pump RPM, or the clock. Use **Overlay position** to move the readings vertically in the preview and on the LCD. The controller’s built-in Animation profile keeps the overlay live after Cooler closes. For a live temperature gauge, the agent returns a palette and chooses a CPU, GPU, or coolant sensor. Applying it configures the hardware service’s built-in Arc profile so the temperature continues to update after Cooler closes.

## One bundle

The `cooler-bundle-amd64.tar.gz` archive contains the desktop app, temperature widget, and hardware engine. Extract it and run `./install` as your desktop user. The installer requests administrator access for the system service and two Corsair USB device rules. When it recognizes the previous Cooler installation, it copies your hardware settings, confirms the replacement sees the same channels and profiles, and removes the old standalone service.

The hardware engine redistributes the unmodified [OpenLinkHub 0.9.6](https://github.com/jurkovic-nikola/OpenLinkHub/releases/tag/0.9.6) binary under GPL-3.0-or-later. Its corresponding source archive and license are included. The installer retains the resources required for hardware control and supplies an empty startup template. The upstream dashboard is disabled. The Cooler GUI and widget use the MIT license in this repository.

When building from this checkout, run `bin/test` for the offscreen tests. Run `setup/bundle` to build the archive in `build/` using the pinned engine binary and source archives.

## Remove the installation

Choose **Settings → Uninstall Cooler**, or close Cooler and run `~/.local/share/cooler/uninstall` as your desktop user. This removes the app, bar widget, related caches, hardware service, USB access rules, and service account. It also deletes the engine’s saved profiles and imported LCD images from `/opt/Cooler/`. The source checkout and any unpacked distribution archive can be deleted separately.

### Installation inventory on this desktop

| Location or registration | What it contains |
| --- | --- |
| `~/.local/bin/cooler` | Cooler executable, including its Qt UI and translations |
| `~/.local/share/applications/cooler.desktop` | Omarchy launcher entry |
| `~/.local/share/icons/hicolor/scalable/apps/cooler.svg` | Launcher icon, linked to Omarchy’s rendered icon when icon sets are available |
| `~/.config/omarchy/icons/{papercraft,arcade}/cooler.svg.tpl` | Cooler templates that Omarchy recolors on theme changes |
| `~/.config/omarchy/icons/original/cooler.svg` | Cooler artwork for the Original icon set |
| `~/.local/state/omarchy/current/icons/cooler.svg` | Generated launcher artwork |
| `~/.local/share/licenses/cooler/LICENSE` | App license |
| `~/.local/share/cooler/uninstall` | Full uninstall command |
| `~/.local/share/cooler/saved-gifs/` | Copies of saved GIFs and their framing, removed by uninstall |
| `~/.local/share/cooler/giphy.key` | GIPHY API key, created when you save a key and removed by uninstall |
| `~/.config/omarchy/plugins/james.cooler/` | Temperature widget, manifest, and three translation files |
| `~/.config/omarchy/shell.json` | The `james.cooler` entry under `bar.layout.right` |
| `~/.cache/cooler/` and `~/.cache/cooler_tests/` | Runtime and offscreen-test caches |
| `/opt/Cooler/` | Bundled hardware engine, its local configuration, logs, saved fan and RGB profiles, and LCD images |
| `/etc/systemd/system/cooler-hardware.service` | Hardware service unit |
| `/etc/systemd/system/multi-user.target.wants/cooler-hardware.service` | Link that starts the service at boot |
| `/etc/udev/rules.d/99-cooler-hardware.rules` | Permissions for Corsair USB IDs `1b1c:0c3f` and `1b1c:0c4e` |
| `cooler-hardware` system user and group | Service identity recorded in the system account databases |
| `~/Work/cooler/` | Source checkout, local Git history, CMake build output, and the distribution archive |

The uninstall script removes the installed files, caches, and service data. It leaves the checkout and shared system logs. A browser may retain history or site data for `http://127.0.0.1:27003` if you previously opened the dashboard. No Arch packages were installed for Cooler.

## Arch package setup

For a package-managed installation, start the hardware service with
`sudo systemctl enable --now cooler-hardware.service` and run
`cooler-bar install` as your desktop user to add the temperature widget.
Reconnect your iCUE LINK hubs if the new device rules have not yet taken effect.
Use either the standalone bundle or the Arch package on a machine. The
standalone uninstaller removes its installation and saved hardware profiles.

Choose **Settings → Uninstall Cooler** to remove a package-managed installation. For manual removal, first run `cooler-bar remove` as your desktop user
and `sudo systemctl disable --now cooler-hardware.service`. Pacman removes
the installed binaries, plugin files, unit, and hardware rules. It retains
the hardware profiles and LCD media in `/var/lib/cooler`, the system account
`cooler-hardware`, and user media and settings in `~/.local/share/cooler/`.
Those can be removed separately after backing up anything you want to keep.
