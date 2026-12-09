# Customizing the Team-Selection UI

SaltLine's included screen is a server-approved logical-team assignment UI.
Consumers can change its team content, restyle its layouts, or replace it with
a consumer-owned screen. A client click remains a request: only a matching
successful owner response may close the screen or advance client flow.

## Choose a customization path

| Goal | Recommended path |
| --- | --- |
| Change team names, descriptions, colors, or logos | Edit `SL_TeamDefinition` display metadata. |
| Change spacing, typography, panel treatment, or button composition | Edit the two SaltLine `.layout` resources. |
| Add consumer-specific imagery, roles, loadouts, or navigation | Build a consumer-owned screen against the public read/submit boundary. |
| Use automatic assignment without a selector | Use the faction adapter's Hide policy and disable the default screen. |

The stock layouts are production Salt Line resources in Core. Editing them
changes the screen for every consumer of that source checkout. A consumer that
must keep its own visual identity should own its screen rather than modifying
the stock layouts in place.

## Changing team content

For a ready-made starting point, set `TeamDefinitionPreset` on
`SL_TeamSelectionComponent` to `SL_TEAM_PRESET_US_USSR_FIA`. SaltLine then
provides US, USSR, and FIA display metadata and base-game logo references. Set
the preset to `Custom` before editing the component's `Teams` array; authored
entries are intentionally ignored while the built-in preset is active.

Configure presentation on each `SL_TeamDefinition`:

```text
SL_TeamDefinition {
  teamKey "US"
  name "US"
  displayName "United States"
  tagline "Mobile NATO-equipped force with flexible combined-arms options."
  authoredDisplayColor 0.11 0.25 0.42 1
  colorName "navy blue"
  logoFavicon "UI/Textures/Editor/EditableEntities/Factions/EditableEntity_Faction_USA.edds"
  logoAltText "United States faction emblem"
  selectionSmokeEffect "Particles/MyMode/TeamSelectionSmoke_US.ptc"
}
```

- `name` is diagnostic and is not displayed as the localized UI name.
- `displayName` and `tagline` accept `LocalizedString` values, including
  localization-table keys.
- `authoredDisplayColor` is the prefab color-picker value. A value with alpha
  greater than zero overrides the packed `displayColor` in the runtime copy.
- `displayColor` is the packed ARGB value used by JSON configuration and the
  replicated read model.
- `colorName` is visible text and should describe the swatch without requiring
  color perception.
- `logoFavicon` is a compact square texture resource. Enfusion does not use a
  Windows `.ico` directly: register a PNG/TIFF source in Workbench and reference
  the imported `.edds` resource.
- `logoImage` is a larger/full logo texture and takes precedence over
  `logoFavicon` in the included screen.
- `logoAltText` is the localization-capable accessible description exposed to
  custom layouts.
- `selectionSmokeEffect` is an optional particle resource exposed to consumer
  world presentation. SaltLine does not spawn it; a consumer may attach the
  authored effect to that team's point marker without duplicating team-color
  configuration.
- When neither texture is configured, or a configured texture cannot load, the
  included option layout keeps the logo placeholder visible and colors it with
  the team's resolved display color.

Unset fields are allowed. The read model falls back to `Team <key>`, gray, and
`unspecified`; a missing tagline is hidden. Display fields do not alter ratios,
capacity, team identity, or faction mappings.

## Restyling the included screen

The screen uses two resources:

- [`SL_TeamSelectionScreen.layout`](../../../addon/UI/Layouts/SL_TeamSelectionScreen.layout)
  owns the dimmer, panel, headings, team-list container, Auto-assign button,
  and status copy.
- [`SL_TeamSelectionOption.layout`](../../../addon/UI/Layouts/SL_TeamSelectionOption.layout)
  is instantiated once for every replicated team and owns its button, color
  swatch, logo, name, tagline, population counts, and unavailable treatment.

You can safely change colors, fonts, padding, alignments, sizes, images, and
non-runtime wording. Preserve the widget types and names used by
[`SL_TeamSelectionScreen.c`](../../../addon/Scripts/Game/SaltLine/UI/SL_TeamSelectionScreen.c):

| Layout | Required widget | Required type or role |
| --- | --- | --- |
| screen | `TeamList` | Parent that accepts dynamically created option rows. |
| screen | `StatusText` | `TextWidget`; runtime writes idle, pending, or rejection copy. |
| screen | `AutoAssignButton` | `ButtonWidget`; requests the empty-key Auto-assign path. |
| option | root widget | `ButtonWidget`; runtime assigns the logical team key and handler. |
| option | `TeamName` | `TextWidget`. |
| option | `TeamTagline` | `TextWidget`; hidden when empty. |
| option | `ColorSwatch` | Any widget supporting `SetColor`. |
| option | `TeamLogo` | Always-visible logo or colored-placeholder container. |
| option | `TeamLogoBackground` | Any widget supporting `SetColor`; receives the team display color. |
| option | `TeamLogoImage` | `ImageWidget`; receives `logoImage` or `logoFavicon`. |
| option | `HumanCount` | `TextWidget`; connected committed humans only. |
| option | `BotCount` | `TextWidget`; present bot actors. |
| option | `TotalCount` | `TextWidget`; actual displayed humans plus bots. |
| option | `MaxCount` | `TextWidget`; human seat limit. |
| option | `AvailabilityText` | `TextWidget`; `FULL`, `UNAVAILABLE`, or `SELECTION CLOSED`. |
| option | `UnavailableOverlay` | Grey presentation layer retained over disabled rows. |

Renaming or changing the required widget types causes lookup/cast failure. The
screen refuses to open when a required top-level widget is absent. Missing
option children degrade partially, but should still be treated as a layout
defect.

The layout resource names are constants in `SL_TeamSelectionScreen.c`; they
are not prefab-configurable in this version. To use different resource paths
without changing SaltLine itself, build a consumer-owned screen.

### Layout considerations

- SaltLine supports up to six enabled teams. Check the panel at the consumer's
  maximum team count rather than validating only a two-team fixture.
- Treat the color swatch as a decorative team accent; the default selector no
  longer exposes the authored plain-English color name as a separate field.
- Keep Auto-assign reachable through keyboard, mouse, and controller focus.
- Verify long localized names and taglines. Avoid widths that work only for
  the checked-in English strings.
- The root is an overlay and receives a high Z order. A consumer-owned HUD may
  need to coordinate input capture and stacking explicitly.
- `StatusText` is runtime-owned. Change its two messages in the screen script
  if the wording must change; a layout-only edit will be overwritten on refresh.

## Enabling the included screen

Attach `SL_FactionIntegrationComponent` next to
`SL_TeamSelectionComponent` and configure:

```text
m_bEnabled 1
m_eUIEntryPolicy 1
m_bUseDefaultSelectionScreen 1
m_bSelectionWindowOpen 1
```

`m_eUIEntryPolicy 1` is `SL_FACTION_UI_REDIRECT`. Vanilla faction button,
click, and random-faction actions are consumed and open the SaltLine screen.
The selection window, connector eligibility, live capacity, and rate limit are
checked again on authority for every request. Roster lock does not blanket-
disable an otherwise valid incremental join.

`m_iSelectionScreenTimeoutMs` controls ordinary timeout. Timing out or trying
to close the modal requests Auto-assign only while a team is available, enters
the same pending state as a team click, and keeps the screen open until
authority accepts. When all teams are full, every team and Auto-assign are
disabled and the screen waits for a slot. A closed selection window disables
all actions and remains visible as server-published state.

Enabled team rows and Auto-assign use the default native hover treatment.
Disabled rows remain grey and do not react to pointer entry. The authored
plain-English color name remains in the display API for consumer-owned screens,
but the included selector does not render it as a separate field.

## Building a consumer-owned screen

A full replacement should use the same narrow read/submit contract as the
included screen.

### Read teams

```text
SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
if (!saltLine.IsTeamDisplayStateReady())
	return;

array<ref SL_TeamDisplayInfo> teams = saltLine.GetTeamDisplayInfo();
int revision = saltLine.GetTeamDisplayRevision();
int metadataRevision = saltLine.GetTeamDisplayMetadataRevision();
bool selectionOpen = saltLine.IsTeamDisplaySelectionWindowOpen();
```

Treat returned objects as disposable display copies. For each team, render
`teamKey`, `displayName`, `tagline`, `GetColor()`, `colorName`, `selectable`,
`unavailableReason`, and the four population values. Logo-aware screens can
additionally render `logoFavicon`,
`logoImage`, and `logoAltText`, or call
`GetPreferredLogoResource()` for the same image-over-favicon precedence used by
the included selector. Spatial consumers can read `selectionSmokeEffect`
directly from the copy or use `TryGetTeamSelectionSmokeEffect(teamKey, effect)`.
Do not read or mutate connectors or `SL_TeamDefinition` on the client.
SaltLine automatically acknowledges `metadataRevision` through the owning
player affiliation component. Gameplay consumers that depend on this metadata
can query `IsPlayerTeamDisplayMetadataReady(playerId)` on authority and keep
only an unacknowledged player out of their spawn/materialization path.

### Request an assignment

Resolve the local player's affiliation component and send the chosen logical
team key with one monotonically increasing positive request ID:

```text
PlayerController controller = GetGame().GetPlayerController();
SCR_PlayerFactionAffiliationComponent affiliation;
if (controller)
{
  affiliation = SCR_PlayerFactionAffiliationComponent.Cast(
    controller.FindComponent(SCR_PlayerFactionAffiliationComponent)
  );
}

if (affiliation)
  affiliation.SL_RequestTeamAssignment(teamKey, requestId);
```

Use `SL_TeamKey.UNASSIGNED` (the empty string) for Auto-assign. Allow only one request
in flight. Handle the owner result only when its request ID matches; close only
when `accepted` is true and `assignedTeamKey` is non-empty. Never send a player
ID, call `AssignSingleExact` on a proxy, call `RequestFaction`, or apply an
engine faction from UI code.

Consumer-owned screens can subscribe to
`affiliation.SL_GetOnTeamAssignmentResult()`. Its arguments are `requestId`,
`accepted`, `requestedTeamKey`, `assignedTeamKey`, `decisionReason`, and
`displayRevision`, in that order.

Ignore results for older request IDs. After a matching rejection, return to
idle without dismissing the screen. For a full-team rejection, keep that row
locally unavailable until the replicated display model has reached the
result's `displayRevision`; this prevents a stale snapshot from briefly
re-enabling the losing choice.

### Own the entry point

For a completely custom screen, configure the stock faction entry as Hide and
add a consumer-owned menu/button that opens the custom UI. This keeps the
vanilla mutation path unavailable while allowing the consumer to own its
layout and navigation.

The stock Redirect implementation opens `SL_TeamSelectionScreen`. Redirect
with the default screen disabled logs an error unless consumer code replaces
that redirect behavior, so Hide plus a consumer-owned entry is the clean
default for full replacement.

## What must not change

UI customization must preserve these boundaries:

- team keys remain opaque and are never treated as faction indexes;
- non-empty team keys use exact assignment: accept that team or reject it;
- Auto-assign uses `SL_TeamKey.UNASSIGNED` (the empty string) and remains the
  deterministic balancing path;
- the client never supplies its player ID;
- the client never applies controller or character faction state;
- unavailable teams stay visible, disabled, and readable;
- pending and rejected requests do not dismiss the screen; and
- hiding or redirecting the UI never replaces authority-side faction-request
  rejection.

## Validation checklist

Iterate in a hosted test world whose game mode carries
`SL_FactionIntegrationComponent` with Redirect and the default screen enabled.
Launch it as a graphical listen server with `-slShowTeamSelectionUI`, which
keeps the screen open for at least 60 seconds. Keep the normal borderless
fullscreen launch mode; do not add `-window` or fixed capture dimensions. Then,
in the same hosted session, check:

- every configured team and Auto-assign are present;
- names, long taglines, swatches, and population values remain readable;
- missing taglines and fallback metadata render sensibly;
- all rows show human, bot, total, and maximum values;
- focus reaches every available choice and Auto-assign;
- full, disabled, and closed-window choices cannot submit;
- timeout or an external close attempt requests Auto-assign only when capacity
  exists and remains open while pending;
- a rejected result restores focus without changing faction;
- the panel fits the target resolution and maximum team count; and
- no click falls through to vanilla `RequestFaction`.

A reviewer judges the rendered UI. Authority behavior belongs to
[`SL-OBS-FACTION-UI`](VALIDATION.md#sl-obs-faction-ui), including request
rejection and mismatch repair diagnostics.

## Related

- [Team selection](TEAM_SELECTION.md) owns the behavioral and authority
  contract.
- [Setup and external API](SETUP.md#optional-faction-and-selection-ui-adapter)
  owns adapter configuration and consumer wiring.
- [Validation](VALIDATION.md#sl-obs-faction-ui) owns acceptance evidence.
