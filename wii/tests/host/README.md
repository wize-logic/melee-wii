# Host tests for the online client's network code

The TLS, WebSocket, matchmaking, update and pad code of `wii/src/slippi` and
`wii/src/launcher/update.c`, built for Linux against small stand-ins for the
Wii's platform (`so_platform_host.c`, `so_tcp_posix.c`, `fake/`), and run
against the real services. `make` builds them in `build/`.

| Program | What it checks |
|---|---|
| `ws_probe` | TLS (certificate, host name) and the WebSocket upgrade to `matchmaking.slippi.gg`; a join with a made-up account gets the service's error |
| `stun_probe` | STUN binding requests to the four public servers, and their answers parsed |
| `mmws_probe` | the whole matchmaking session thread (`so_mmws.c`) with a made-up account |
| `https_probe [url [file]]` | an HTTPS GET with redirects (GitHub's API, a release download) |
| `pads_test` | 9-byte pads and the player drop helpers (`so_pads.c`) |
| `delay_adj_test` | when the input delay changes during a game (`so_delay_adj.c`); with `--replay DELAY LEAST`, a recorded game's polls on stdin (`gamelog.py --csv`): the changes it would have made, and an estimate of the waits for inputs after them |
| `suggest_test` | Slippi 3.7.0's input suggestions (`so_suggest.c`): which controller changes are sent, which received ones feed the predictions, when an opponent's are ignored |
| `update_probe` | the launcher's update check and install, against the real releases, into a scratch folder |

`SO_CLOCK=<UNIX seconds>` makes them run as a Wii whose clock says that
(`SO_CLOCK=0`: never set), for the certificate date checks in `so_tls.c`.

None of them sends a real account. `update_probe` installs the latest
release into `build/sd/` (it pretends to be version 0.9.0).
