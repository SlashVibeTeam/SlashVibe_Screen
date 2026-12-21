# Plugin previews

The Simulator's plugin switcher host streams these real plugin screens and
builds card thumbnails from them the way the Mac does: the left 480 x 480 of
the 800 x 480 frame, scaled to 224 x 224.

| Plugin | Source in SlashVibe-Plugins (commit `295da17`) |
| --- | --- |
| Meeting | `diy-plugins/meeting/project/preview.jpg`, with sample transcript text |
| Music Player | `diy-plugins/music-player/project/preview.jpg` |
| Pomodoro | `diy-plugins/pomodoro/project/pomodoro/preview.jpg` |
| To-do | `diy-plugins/todo/project/preview.png`, scaled to 400 x 240 JPEG quality 85 |

Each is a 400 x 240 Baseline JPEG, half the device resolution; the Simulator
draws it at twice the size. Plugins without a preview show their name on the
card, as on a device before the first thumbnail arrives.

To regenerate, put the four files as `meeting.jpg`, `music-player.jpg`,
`pomodoro.jpg` and `todo.jpg` in one directory and run
`python3 simulator/assets/plugin_previews/generate.py DIR`.
