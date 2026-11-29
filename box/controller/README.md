# App Controller

This project keeps two interfaces and one shared protocol/state layer.
`web/` is the desktop browser UI; `mobile/` is the touch UI. Both import `shared/`.
The host provides MIDI transport, never device-specific application semantics.

Enable Web and/or Mobile in Creator Lab. Preview uses `?demo=1` and no hardware.
Export writes a portable `.clcontrol` file and/or a static website folder.
The source App ID/version are bound automatically by Creator Lab at build time.

The example uses CC20 for a normalized value and CC21 to query it, channel 1.
`device/companion.h` decodes both USB and BT events and sends device feedback.
Call `creator_controller_event(platform,event,yourValue)` from your App's event
handler and refresh its screen when it returns true. New app-blank projects are
wired to this example; other App templates require integrating the handler or
adapting `shared/protocol.js` to their own existing messages. This is an App-side
SDK helper, not new firmware. Deploying headers never changes a physical device.

`openDevice` verifies the target App identity/version before sending App messages.
Desktop browsers need Web MIDI support; mobile native USB support depends on the
companion host. BT packet framing is never implemented by controller authors.
Keep framework outputs and assets local. Do not embed credentials in controllers.
