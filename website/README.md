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

`.github/workflows/website.yml` builds on pushes to `main` that touch `website/` and publishes to GitHub Pages. It needs Pages set to deploy from GitHub Actions in the repository settings, a custom domain in those settings, and the `MILSLOP_STATUS_URL` Actions variable.

The site is built for the root of the custom domain. Without one, Pages serves it from the project address, `https://<owner>.github.io/milslop/`, and the build needs `--base-path milslop`.

Pages has no fallback for client-side routes, so the workflow copies `index.html` to `404.html`. A direct visit to `/systems` gets the app with a 404 status, and the app routes from there.

## Links

The Discord, Workshop and contact links are constants in `src/main.rs`. A link left as `None` is hidden.
