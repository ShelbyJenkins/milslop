# Mil Slop website

The public site for the Mil Slop servers. It is a client-side Dioxus app styled with Tailwind and published to GitHub Pages.

## Develop

Needs the `wasm32-unknown-unknown` target and `dx`, the Dioxus CLI.

```sh
rustup target add wasm32-unknown-unknown
cargo binstall dioxus-cli@0.7.10
dx serve
```

`dx` compiles `tailwind.css` into `assets/tailwind.css` on every build and downloads the Tailwind CLI the first time. The generated file is committed so `cargo check` works without `dx`.

Debug builds with an empty roster show sample servers. A debug-only `MILSLOP_STATUS_URL` overrides the roster. That endpoint must allow the development origin.

`index.html` is the page shell, holding the fonts, meta tags and link-preview text. `dx` substitutes its placeholders (`{app_title}`, `{base_path}` and the like) and the first closing head tag as plain text, so keep them out of comments there.

## Server status

Add one entry per server to [hosts.json](hosts.json). Verify the HTTPS response lists the same public game IPv4 and UDP port before publishing.

```json
[
  {"statusUrl": "https://west.example.com:8443/servers.json", "address": "203.0.113.24:2001"}
]
```

The build rejects invalid or duplicate endpoints and game addresses without contacting the servers. Each page load or manual refresh makes one GET per host. Latency measures time to the HTTPS response headers.

Each response contains `updatedAt` (Unix seconds) and one row in `servers`. A failed read, an address mismatch or data older than two minutes disables joining. **No reply** means the host reported the game offline. The copy icons put the server name or IP on the clipboard. Direct Join takes the port separately.

For **Join via Steam**, add `"lobbyId": "<public lobby UUID>"` to that server's entry. Match the UUID to its current public IP and port. Recheck it after re-registration. Without it, **Open game** launches Reforger for manual Direct Join.

**Retry join** resends the same Steam invitation if loading stalls before Workshop downloads start. Enter passwords only in Reforger.

## Arena art

`assets/arenas` holds copies of the add-ons' `UI/Textures/LoadingScreens` images, cropped to 16:9 and at most 1920 wide. `src/arenas.rs` repeats each arena's start message text, font size and alignment. Update both when the game changes them.

## Deploy

```powershell
./tools/Publish-Website.ps1
```

Run from the revision that passed the Website check. The script rebuilds the site and replaces `gh-pages` with one commit. Publish the previous roster to undo a listing.

`dx` copies everything in `public/` to the site root. `public/CNAME` holds the custom domain, and the site is built for the root of that domain. Pages drops the domain from its settings when a publish leaves the file out, so the script refuses to run without it.

Pages has no fallback for client-side routes, so the script copies `index.html` to `404.html`. A direct visit to `/systems` gets the app with a 404 status, and the app routes from there.

## Links

The Discord and Workshop links are constants in `src/main.rs`. A link left as `None` is hidden.

The footer's social accounts are `SOCIAL_LINKS` in the same file. A `None` address shows the name without a link.
