# Mil Slop website

The public site for the Mil Slop servers. Home has the live server browser, Systems lists the add-ons the servers run, and About covers joining, credits and links. It is a client-side Dioxus app styled with Tailwind and published to GitHub Pages.

## Develop

Needs the `wasm32-unknown-unknown` target and `dx`, the Dioxus CLI.

```sh
rustup target add wasm32-unknown-unknown
cargo binstall dioxus-cli@0.7.12
dx serve
```

`dx` compiles `tailwind.css` into `assets/tailwind.css` on every build and downloads the Tailwind CLI the first time. The generated file is committed so `cargo check` works without `dx`.

Debug builds with no status URL show six sample servers, one for each state a row can be in. Set `MILSLOP_STATUS_URL` before `dx serve` to read a real status document instead.

`index.html` is the page shell, holding the fonts, meta tags and link-preview text. `dx` substitutes its placeholders (`{app_title}`, `{base_path}` and the like) and the first closing head tag as plain text, so keep them out of comments there.

## Server status

The server browser reads one JSON document from `MILSLOP_STATUS_URL`, fixed at build time. The page reads it on load, every 30 seconds, and on Refresh. Whatever serves it must allow the site's origin through CORS.

```json
{
  "updatedAt": 1797000000,
  "servers": [
    {
      "name": "MIL SLOP | Adelaide at Sea",
      "scenario": "HMAS Adelaide: the ship at sea",
      "addons": 7,
      "players": 41,
      "maxPlayers": 64,
      "online": true,
      "password": false,
      "address": "203.0.113.24:2001"
    }
  ]
}
```

`updatedAt` is the Unix time, in seconds, of the service's last update. The page flags status older than two minutes. `address` is the game's `host:port`. A row with any other address, or a `maxPlayers` of zero, is skipped.

## Joining

Join now opens `steam://run/1874880//-client%20<host:port>/`. Steam starts Arma Reforger with the server's address as the `-client` launch argument, and may ask the player to allow it.

## Deploy

```powershell
./tools/Publish-Website.ps1
```

The script builds a release bundle and force-pushes it to the `gh-pages` branch as a single commit. GitHub Pages serves that branch, so the live site changes only when the script runs, never on ordinary pushes. Set `MILSLOP_STATUS_URL` in the same shell first, or the published server list shows as unreachable.

`dx` copies everything in `public/` to the site root. `public/CNAME` holds the custom domain, and the site is built for the root of that domain. Pages drops the domain from its settings when a publish leaves the file out, so the script refuses to run without it.

Pages has no fallback for client-side routes, so the script copies `index.html` to `404.html`. A direct visit to `/systems` gets the app with a 404 status, and the app routes from there.

## Links

The Discord, Workshop and contact links are constants in `src/main.rs`. A link left as `None` is hidden.
