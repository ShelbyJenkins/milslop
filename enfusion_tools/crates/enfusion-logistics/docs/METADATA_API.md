# Workshop metadata contract

Evidence level: live-verified on 2026-08-10 against the public Arma Reforger
Workshop; the changelog and listing routes below live-verified on 2026-08-15.

There is no official Workshop API of any kind — no documented JSON endpoint, no
authenticated one, and no search service. Every route here is the public
website's own server-rendered payload, read the way the website reads it.

## Routes

Three routes, none authenticated, all answering HTML with a JSON payload in the
`__NEXT_DATA__` script element at `props.pageProps`.

- `/workshop/{modId}` — one add-on's current revision. A missing add-on
  returns HTTP 404; the ID `0BADF00DDEADC0DE` was used to verify that response.
- `/workshop/{modId}/changelog?page={n}` — the same detail payload plus a page
  of revision history. Pages are one-based and report `page` and `perPage`
  alongside a total `count`.
- `/workshop?search={text}&tags={tag}&sort={order}&page={n}` — the public
  listing. Note the collection path carries **no** trailing slash here, unlike
  the detail route's parent.

## Detail route

The page props contain `pathId`, `asset`, `assetVersionDetail`, and
`getAssetDownloadTotal`. The route query also repeats the ID. The client
requires all three identities to agree.

The asset supplies its ID, name, type, summary, description, license, author,
current version, current size, game version, timestamps, tags, visibility
flags, version history, scenarios, and the current dependency tree. The
current-version detail supplies the changelog and repeats the current scenario
and dependency lists. The download-total object supplies the aggregate count.

Version history entries carry the version string, game version, file size,
publication and approval flags, timestamps, asset ID, and scenario and
dependency counts. **The page caps this list at ten entries** — verified
against `595F2BF2F44836FB`, whose full history is fifty revisions but whose
detail page lists ten. The crate reports them as `recent_versions` and does not
present them as a complete history.

Dependency entries recursively carry an asset ID and name, exact version, file
size, publication and visibility flags, and nested dependencies. A current
dependency tree with sixty direct entries decoded successfully. **The crate
keeps only the direct entries** and drops the nesting: a caller that needs a
dependency's own dependencies looks that dependency up, and a rendered nested
tree costs far more than the question it answers.

**The nesting is never populated, because Enfusion declarations are flat.**
An add-on names every add-on it needs, transitively, so the published tree is
always one level deep. Measured 2026-08-15 across ten published add-ons —
`595F2BF2F44836FB`, `5B02128D896F7DE8`, `5D1880C4AD410C14`,
`5DC89330D9F0942E`, `646A772C984B0453`, `66ECE6181C091797` (25 direct),
`68DB5125D9B16A0B` (60 direct), `5D58A217A9611AFB`, `59D64ADD6FC59CBF`, and
`672854768F3AE3C6` — total tree nodes equalled direct entries in every case,
with no identity reachable only through a nested list. The same holds on disk:
across 124 installed add-ons, all 59 that declare dependencies already declare
their whole installed closure, none excepted. The field stays modeled so that
a service that started populating it fails the strict decode rather than being
silently truncated.

`licenseText` is dropped from the reported metadata while the license name is
kept. It was the single largest retained field measured — 5,764 bytes for
`595F2BF2F44836FB` — and it is boilerplate legal text, not information about
the add-on.

## Changelog route

`props.pageProps` is a superset of the detail route's: the same `pathId`,
`asset`, `assetVersionDetail`, and `getAssetDownloadTotal`, plus `changelogs`
(`count` and `rows`), `page`, and `perPage`. The `asset` object is identical in
shape to the detail route's, so one contract type serves both.

Thirty rows per page, one-based, verified against `595F2BF2F44836FB`: fifty
revisions across a full page of thirty and a second page of twenty. Page one's
first row is the current revision, and its `changelog` is byte-identical to
`assetVersionDetail.changelog`.

Each row carries that revision's own `version`, `changelog`, `gameVersion`,
`totalFileSize`, `scenarios`, approval and publication flags, timestamps, and a
`dependencyTree`. The tree's `dependenciesFull` entries carry `id`, `layer`,
and a `version` that was **null on every observed historical revision**. Only
`layer == 0` entries were observed, and only those are kept.

This asymmetry is load-bearing: the Workshop publishes named, version-pinned,
sized dependency entries only for an add-on's *current* revision. A lookup
pinned to an older revision therefore reports dependency identities alone, with
name, version, and size absent rather than invented. When the requested
revision happens to be the current one, the richer form is used.

**`minGameVersion` is not a game version.** It decodes as the number `1` on
every row and every detail-page version entry observed. It is modeled as an
ignored field and deliberately not surfaced; reporting it as a minimum game
version would be reporting a value that does not mean that.

Two type flips exist between routes and are modeled as untyped values rather
than reconciled: `platformCompatibility` is a number on a changelog row and a
string inside that row's `dependencyTree`, and `platformCompatibilityValue` is
a string on the row and a number inside the tree.

## Listing route

`props.pageProps` is exactly `search`, `page`, and `assets` (`count` and
`rows`) — verified stable across a text query, a two-tag query with an explicit
sort, and the unfiltered landing page. Absent search text is reported as an
empty string, not null. Sixteen rows per page.

A listing row is a strict subset of the detail route's asset: no `description`,
`license`, `licenseText`, `screenshots`, `contributors`, `reported`, `ratings`,
`gameVersion`, `obsolete`, `scenarios`, `versions`, or `dependencies`. It is
modeled as its own contract type so a field disappearing from either route
stays a loud decode failure on that route.

**A listing row publishes no game version.** Its `dependencyTree.gameVersion`
reads `1.2.1.169` while the same add-on's detail page reports `1.8.0.10`, so
the tree's value is not the add-on's game version and is not reported as one.

Parameter semantics, all live-verified:

- `page` is one-based. `page=0` returns HTTP 404. A page past the end returns
  HTTP 200 with zero rows.
- `tags` repeats the parameter to pass several, and the service ORs them.
  Comma-joining them into one parameter matches nothing. Tags are free text,
  not a maintained vocabulary, so they cannot be typed as an enum.
- `sort` accepts `popularity` (the default), `newest`, `subscribers`, and
  `version_size`. `version_size` orders ascending — the smallest add-on first.

**There is no query language.** The service matches whitespace-separated terms
as case-insensitive substrings, ANDed together. `AND`, `OR`, `-`, `+`, and
quotation marks are matched as literal text: `elicopt` returns 609 results, and
`heli hawk` and `hawk heli` both return the same 18. Any surface that exposes
this search has to say so, or a caller will spell a query the way a search
engine would and read zero results as "nothing exists".

## Shared parsing rules

Author objects may include `personalBlocked`; pages without that property were
also observed. Nullable author roles, tag categories, license text, and asset
metadata remain nullable. Other modeled objects reject unknown fields so page
shape drift becomes a typed decode failure rather than a silent default.

Live probes covered these shapes:

- `661949530F712567`: version history and one dependency.
- `69543D1775299C32`: two dependencies.
- `5CA8F34E77DD532C`: optional author blocking state.
- `5614E481506D2979`: no dependencies.
- `65D88A016CFB320F`: three scenarios.
- `68DB5125D9B16A0B`: two scenarios and sixty dependencies.
- `595F2BF2F44836FB`: fifty revisions across two changelog pages, two
  dependencies, eleven scenarios.

The pages under `tests/pages/` pin these shapes for the parser tests. They keep
the fields and types of captured pages with made-up content, and hold only the
`__NEXT_DATA__` element, since that is the entire parsed contract.

## Caching

Lookups are cached in memory, keyed by identity *and* requested revision, and
shared across every clone of a client. Both "no such add-on" and "no such
revision" are cached answers; transport and contract failures never are.

Search results are not cached. A listing is a view of a catalog other people
are publishing into, and it is one cheap round trip to re-ask.

## Transport

The synchronous client uses the workspace's exact `reqwest` 0.13.2 selection
with default features disabled and only blocking and Rustls transport enabled.
This matches the HTTP client version declared by the workspace's RMCP
dependency and avoids introducing another HTTP implementation.

Connections are pooled, and this is why batched lookups are issued
sequentially rather than concurrently. Measured over ten sequential lookups on
one client: the first paid a 205 ms TLS handshake, the rest cost about 30 ms
each with `connect=0.000s` confirming reuse — roughly 725 ms in total. A thread
pool would save a fraction of a second, make a blocking library spawn threads
its callers did not ask for, and turn a polite request sequence into a burst
against an undocumented endpoint nobody granted us.
