# Cooler

![Cooler on Omarchy](share/screenshot.png)

Cooler monitors CPU temperature and controls Corsair iCUE LINK hardware through OpenLinkHub 0.9.6. Click the temperature in the Omarchy top bar or open **Cooler** from Super+Space.

Select a channel by hub and channel number. Fan channels offer Quiet, Balanced, and Performance, backed by OpenLinkHub's Quiet, Normal, and Performance curves. The panel shows temperature and RPM when the selected channel reports them. RGB channels offer Off, Solid, and Rainbow. Use **LED colors** or L to set a solid hex color for the selected channel. The AIO LCD can show coolant, CPU or GPU temperature, combined readings, or a clock.

**Fixed speed and custom curves**, and **LCD images** open the relevant OpenLinkHub dashboard controls. To set a fixed speed with automatic curve support still enabled, create a static temperature profile and assign it to the fan channel in the hub's device page. Custom curves are also assigned there.

The top bar reads Linux's CPU sensor every five seconds while visible. The app refreshes every four seconds while active. OpenLinkHub listens on loopback and manages the hardware independently of the app.

| Key | Action |
| --- | --- |
| Space | Refresh readings |
| L | Open the LED color picker |
| ? | Show keyboard shortcuts |
| Q | Close the window |

## Build and install

Run `bin/test` for the offscreen suite and `cmake --install build --prefix ~/.local` to install the launcher entry. Copy `plugin/` to `~/.config/omarchy/plugins/james.cooler/` and run `omarchy bar put james.cooler --section right` to enable the widget on this desktop. The widget points at the Cooler binary in James's local install.

The launcher and CPU monitor work without OpenLinkHub. Hardware controls require the service. The optional `setup/install-openlinkhub` script takes the official 0.9.6 amd64 release tarball, pins its SHA-256 hash, and installs the upstream service with USB rules for the iCUE LINK hub and AIO LCD only.
