# OBS NicoLive Mirror — 24-hour Information Broadcast

## What it does

The information broadcast is a separate OBS Browser Source. It rotates through weather, RSS news, NicoLive/Kick streamer data, reviewed AI streamer articles, and recent JMA disaster bulletins. A scrolling ticker remains visible between scenes.

The local information overlay server binds to 127.0.0.1 only. It is independent from the NicoLive comment overlay server.

## Default data sources and refresh intervals

| Content | Source | Refresh |
| --- | --- | ---: |
| Regional forecast | JMA forecast JSON | 30 minutes |
| Earthquake / weather bulletins | JMA high-frequency Atom feeds | 60 seconds |
| News headlines | Configured RSS (default NHK general news feed) | 5 minutes |
| NicoLive / Kick live streamers | KANACHIN ranking /api/home-ranking-data | 15 seconds |
| Reviewed AI streamer articles | KANACHIN ranking /api/live-ai-reviewed | 60 seconds |
| Scene rotation | Local scheduler | Configurable, 20–180 seconds |

The ranking source tries the configured Tailscale Funnel endpoint first and then the Cloudflare Workers fallback. Only current ranking frames are shown; old frames are marked stale or omitted. AI streamer articles are displayed only when the ranking API marks them human-reviewed and their expiry is still in the future.

## Initial settings

- Ranking primary: https://kane-nao.tail7d733c.ts.net
- Ranking fallback: https://kanachin-app-collection.kanenao0224.workers.dev
- Weather area code: 270000 (Osaka; change this in the tool for another forecast area)
- News RSS: https://www.nhk.or.jp/rss/news/cat0.xml
- Display mode: full-screen information program; transparent overlay mode is also available.
- Auto-start: off by default. Enable it in the tool to register the desktop app for Windows login startup and start the information data scheduler when it opens.

## OBS setup

1. Open OBS and enable its WebSocket server.
2. Open the OBS NicoLive Mirror tool and connect to OBS.
3. Configure the ranking endpoint, weather area code, RSS feed and display mode.
4. Start the 24-hour information scheduler.
5. Select an OBS scene and add the 24-hour information program Browser Source.
6. Start the OBS stream separately when ready.

The full-screen mode is intended for a dedicated information-program scene. Transparent overlay mode is intended to sit above an existing video or mirror scene.

## Reliability and limitations

- Failed refreshes preserve the last successful content and show stale/error state instead of fabricating new values.
- JMA feeds are polled once per minute and duplicate bulletins are deduplicated. JMA's public feed may be delayed or temporarily unavailable; this is not an emergency warning guarantee.
- The app currently updates the OBS Browser Source content. It does not automatically start or stop the OBS stream.
- Continuous operation requires the Windows PC, network, OBS and desktop app to remain available. Disable Windows sleep and use a UPS / wired network where appropriate.
- Before unattended operation, test the scene, audio, source refresh and reconnect behavior on the actual OBS PC for an extended period.
