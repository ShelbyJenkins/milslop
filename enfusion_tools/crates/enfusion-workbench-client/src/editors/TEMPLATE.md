# Section Status

Every `##` section in this template must have one row. `Status` accepts only
`done`, `pending`, `n/a`, or `will not implement`.

- `done` means the required implementation and qualification are complete.
- `pending` means required implementation or qualification remains.
- `n/a` means the editor cannot enter the state or the section does not apply.
- `will not implement` means the state is reachable but intentionally
  unsupported. Its Details must explain why, what the caller receives or does
  instead, and what new evidence would justify reconsidering the decision.

### Evidence retention

Every completed section must leave behind an implementation profile, not only
a statement that a probe passed. Retain stable selectors, accepted input
shapes, correlation rules, allowed actions, and observable postconditions.
For every retained UI Automation element, record its relationship to the
modal or editor root, AutomationId (including an observed absence), control
type, semantic name or text, relevant patterns and enabled/selected state,
and the selector/action used against it. Retain the setup state, exact action
sequence, resulting modal sequence, and observable postcondition alongside
that profile. Screenshots and prose conclusions support the evidence but do
not replace this structured information.

Record a live PID, HWND, or UI Automation runtime ID only as evidence that the
fresh per-session capture works; never treat a value from a previous
Workbench session as a reusable selector. Instead retain the capture method,
scope, and lifetime rule for each ephemeral identity. A future implementation
must be able to capture fresh identities, match them against the retained
profile, and fail closed when the observed shape differs.

| Heading | Status |
|---|---|
| Save workflow | pending |
| Window Identity | pending |
| Document Multiplicity | pending |
| Tab Identity | pending |
| Modal Trigger Inventory | pending |
| Save Modal | pending |
| Save As Modal | pending |
| External Modification / Reload Modal | pending |
| Destination Collision / Overwrite Modal | pending |
| Other Blocking Modals | pending |
| State | pending |
| Open Editor | pending |
| Open Existing Document | pending |
| Save for *bound* document | pending |
| Save As for *bound* document | pending |
| Save As for *unbound* document | pending |
| Graceful Close | pending |
| Close and Discard Unsaved | pending |

## Save workflow

Define the editor-specific decision flow for clean, bound-dirty, and
unbound-dirty documents, including how an unexpected Save or Save As modal is
handled. This section is required in every editor README and must be updated
in place rather than removed when the template is applied.

### Evidence to retain

- The complete decision table for clean, bound-dirty, and unbound-dirty
  documents, including impossible states.
- The exact document identity required by each branch: editor HWND, captured
  tab identity where applicable, and bound resource path.
- The action that is safe in each branch, the actions that must never be
  issued, and the caller-visible result when intervention is required.
- Every unexpected modal branch, its safe resolution or cancellation, and the
  condition that prevents the upstream operation from continuing.

### Status
### Details

# Window and Tab Behavior

Record every identity needed to observe the editor, select an exact document,
and attribute an owned modal. A visible label is descriptive state, not a
unique document identity.

## Window Identity

### Evidence to retain

- The stable editor-root AutomationId and the rule that constrains it to the
  expected Workbench PID.
- Caption patterns for every reachable document state, including dirty
  markers, plus whether a title can identify the active document.
- The window cardinality and lifecycle rule: which HWND is the editor owner,
  when it is replaced, and what proves that the surface is closed.
- Module-presence behavior and any disagreement between module presence and
  window observation.

### Editor Root AutomationId

Record the exact UI Automation root identifier.

#### Status
#### Details

### Workbench Process

Confirm that the editor window belongs to the expected Workbench PID.

#### Status
#### Details

### Editor HWND

Record which top-level HWND owns the editor and whether closing and reopening
replaces it.

#### Status
#### Details

### Window Cardinality

Record whether one or multiple editor windows can exist in one Workbench
process.

#### Status
#### Details

### Fresh-Open Title

Record the exact title with no bound document.

#### Status
#### Details

### Unbound Clean Title

Record the exact title or mark this state impossible.

#### Status
#### Details

### Unbound Dirty Title

Record the exact title and dirty marker or mark this state impossible.

#### Status
#### Details

### Bound Clean Title

Record the exact pattern and resource-path spelling.

#### Status
#### Details

### Bound Dirty Title

Record the exact pattern and dirty marker.

#### Status
#### Details

### Active-Document Title Behavior

Record whether selecting a document changes the window title and whether
inactive dirty documents remain observable.

#### Status
#### Details

### Module Presence

Record presence before first open, while open, and after close, including
whether presence latches.

#### Status
#### Details

### Close Observation

Record the evidence that distinguishes a closed surface from an open surface
with no document.

#### Status
#### Details

## Document Multiplicity

### Evidence to retain

- Whether unbound documents are possible, their maximum observed count, and
  their distinguishing labels.
- The document arrangement and cardinality: one replaceable surface, separate
  windows, or a tab set under one owner HWND.
- Duplicate-name behavior, exact open/reopen behavior, and the identity used
  to disambiguate documents with equal visible labels.
- The scope of Save and Close, including whether they act on the selected
  document, an editor window, a module, or the whole Workbench process.

### Unbound Documents Allowed

Record whether the editor can contain an unbound document and how many.

#### Status
#### Details

### Simultaneous Documents

Record the maximum observed document count and whether documents use tabs,
separate windows, or a single replaceable surface.

#### Status
#### Details

### Duplicate Names

Record whether documents with the same basename, full path, or unbound
placeholder can coexist.

#### Status
#### Details

### Open Behavior

Record whether opening an already-open resource selects the existing document
or creates another instance.

#### Status
#### Details

### Save Scope

Record whether Save affects the active document, a specified document, or
every open document.

#### Status
#### Details

### Close Scope

Record whether Close affects a document, an editor window, the editor module,
or the Workbench process.

#### Status
#### Details

## Tab Identity

Mark this section not applicable when the editor has no document tabs.

### Evidence to retain

- The tab-bar AutomationId, tab control type, selection pattern, and selected
  tab-count invariant.
- The complete target shape: owner HWND, Workbench PID, tab runtime identity,
  observed label, selection-container identity, and selected-at-capture state.
- Runtime-identity lifecycle across selection, dirty changes, save, rename,
  close, and reopen; record which transitions replace the identity.
- Dirty-label grammar for active and inactive tabs, including duplicate-label
  cases and the proof that selection by runtime identity reaches the intended
  document.
- The modal-attribution rule that combines the owner HWND with a current or
  captured tab identity, plus any narrow elimination rule for a sole remaining
  captured document.

### Tab Bar AutomationId

Record the exact selection-container AutomationId.

#### Status
#### Details

### Tab Control Shape

Record the tab control type, selection pattern, and expected selected-tab
count.

#### Status
#### Details

### Runtime Identity

Record the UI Automation runtime ID and whether it survives selection,
dirty-state changes, and save or rename operations.

#### Status
#### Details

### Bound Clean Label

Record the exact label pattern.

#### Status
#### Details

### Bound Dirty Label

Record the exact label pattern and dirty marker.

#### Status
#### Details

### Unbound Clean Label

Record the exact placeholder or mark this state impossible.

#### Status
#### Details

### Unbound Dirty Label

Record the exact placeholder and dirty marker or mark this state impossible.

#### Status
#### Details

### Inactive Dirty Visibility

Confirm whether dirty state remains visible without selecting the tab.

#### Status
#### Details

### Active-Document Correlation

Record how the selected tab correlates with the window title and any
script-side current-document probe.

#### Status
#### Details

### Exact Targeting

Demonstrate selecting the captured runtime identity when duplicate visible
labels exist.

#### Status
#### Details

### Modal Attribution

Demonstrate that the modal owner HWND and selected captured tab identity
identify the source document.

#### Status
#### Details

# Modals

Status and Details here are for templating. Do not edit.

For every modal, record its trigger operation and document state, Workbench
PID, modal HWND, owner editor HWND, title, root AutomationId, identifying text,
and every actionable control's name, control type, AutomationId, and runtime
ID. Record whether the modal identifies the source document, how it is
correlated when it does not, what each action does, whether another modal
follows, and the observable dismissal postcondition.

## Modal Trigger Inventory

Record whether each operation is modal-free or its complete modal sequence:
open editor, open existing, save, save as, rebind, close document, close editor,
Save All, quit, enter play mode, reload, and an external write to an open
resource. Qualify bound clean, bound dirty, unbound clean, and unbound dirty
states where each state is possible.

### Evidence to retain

- A state-by-operation matrix that names every tested input state and says
  whether it was modal-free, produced one modal, or produced a modal sequence.
- For each sequence, the ordered modal profile references and the transition
  caused by each allowed action.
- The exact state combinations that are impossible, untested, unsafe, or
  intentionally unsupported; do not infer them from adjacent states.
- The operation's successful postcondition and its cancellation or failure
  postcondition, including whether the Workbench message loop was blocked.

### Status
### Details

## Save Modal

The save, discard, and cancel UIA actions must be learned for each editor.
Record whether Save on an unbound document opens Save As, whether multiple
dirty documents produce repeated prompts, and whether the prompt names the
exact document. Multi-resource prompts must also capture every listed
resource and any selection controls.

### Evidence to retain

- The trigger operation, document binding and dirty state, and whether the
  prompt is emitted once or once per dirty document.
- The modal root profile: title variants, AutomationId, semantic text, owner
  relation, and the exact `Yes`, `No`, and `Cancel` control shapes.
- The source-document correlation rule, including the path, resource list, or
  tab identity the prompt exposes or omits.
- The proven effect and dismissal postcondition for Save, Discard, and
  Cancel, including any next modal and resulting clean, closed, or unchanged
  document state.

### Status
### Details

## Save As Modal

The discard and cancel UIA actions must be learned for each editor.
Save requires navigating a file tree, which is out of scope, so it is not required.

This will trigger a response to the agent request next action.

Record the triggering document's binding state, suggested filename, required
extension, filename-edit identity, Cancel control, resource-tree identity,
and whether the picker is owned or exposed as an ownerless process modal.
Confirm that Cancel aborts the triggering operation without changing the
document or creating a resource.

### Evidence to retain

- The trigger's document identity, binding state, suggested file name,
  extension rule, and destination constraints.
- The modal root profile and all stable filename-edit, resource-tree, OK,
  Cancel, New Folder, and relevant selection-control shapes.
- Whether the picker is owned by the editor or is an ownerless Workbench
  modal, and how it is attributed in either case.
- The proven Cancel result. If picker completion is deliberately out of
  scope, record that boundary and do not present the unimplemented path as a
  safe action.

### Status
### Details

## External Modification / Reload Modal

Qualify an external write while the same resource is open in clean and dirty
states. Record how the modal identifies the resource, every reload/keep-local
action including any apply-to-all variants, whether it blocks the editor
message loop, and whether a follow-up save can race the modal.

### Evidence to retain

- The external-write trigger, resource state, timing sensitivity, and whether
  the file watcher can race the original operation.
- The modal root profile, resource-identifying text, owner relation, and all
  Reload, Keep Local, Yes to All, and No to All control shapes.
- The state and disk postcondition for each control, including whether dirty
  in-memory content, the external bytes, or both are retained.
- Whether the modal blocks the message loop and the rule that prevents later
  operations from racing it.

### Status
### Details

## Destination Collision / Overwrite Modal

Qualify a Save As or duplicate destination that already exists. Record
whether submission is disabled, rejected inline, or followed by another
modal. If a modal appears, capture its destination identity and replacement,
retry, and cancel controls. Confirm the non-destructive cancel result.

### Evidence to retain

- The existing destination identity and the exact operation that creates the
  collision.
- Whether submission is disabled, rejected inline, or opens a follow-up modal,
  including the root and actionable-control profile for each branch.
- The proven result of Replace, Retry, and Cancel, with explicit evidence that
  Cancel preserves the existing destination and the source document.
- Any generated sidecar, metadata, or resource-registration consequence that
  affects whether a replacement is safe.

### Status
### Details

## Other Blocking Modals

Record any additional modal produced by a core action, including validation,
registration, import, or editor-specific dialogs. Capture enough identity and
controls to classify it, cancel it safely, and report the operation that was
interrupted. Mark this section not applicable only after all modal-trigger
inventory operations have been exercised.

### Evidence to retain

- The operation, editor state, and external condition that triggers each
  otherwise-unclassified modal.
- Its full root and actionable-control profile, source-document correlation
  rule, and safe cancellation or reporting behavior.
- The exact caller-visible interruption result and the postcondition after
  cancellation, confirmation, or failure.
- Why the modal does not belong to Save, Save As, Reload, or collision; this
  prevents later implementations from silently classifying it by text alone.

### Status
### Details

# Core Actions

## State

Detects if editor is open and captures identifiers such as window id, tabs, open documents, and document bound/unbound and dirty/clean state.

### Evidence to retain

- Every observation channel used: helper response, UI Automation root, window
  enumeration, title grammar, tab snapshot, and filesystem or resource probe.
- The exact state model, including impossible variants, required cross-channel
  agreement, and typed mismatch/error conditions.
- The serialized target payload needed by later actions: editor kind, PID,
  HWND, resource path, binding state, dirty state, and tab identity where
  applicable.
- The freshness and lifetime rules: which fields must be recaptured after a
  close, reopen, rename, Save As, or Workbench restart.

### Status
### Details

## Open Editor

Open a brand new editor with no document targeted.

### Evidence to retain

- The exact script or host operation, its request shape, and preconditions.
- The observable editor-root and HWND postcondition, including whether opening
  reuses an existing surface or creates a new one.
- The no-document state shape and any modal, timeout, or failure result.
- The clean-up route used by the qualification, so future tests do not leave
  an accidental editor surface behind.

### Status
### Details

## Open Existing Document

Open a brand new editor, or, if only a single editor may be open, use the
existing editor with an existing *bound* document.

Pre-validates that the document exists before sending the command.

### Evidence to retain

- Accepted path and resource-identity forms, binding/registration prerequisites,
  and extension or document-type constraints.
- The exact open operation and whether it selects an existing document,
  replaces a current document, opens a tab, or opens a new editor window.
- The resulting fresh document target: PID, HWND, tab identity where
  applicable, observed label/title, and bound resource path.
- Any modal-free guarantee, expected modal profile, or error/postcondition for
  an invalid, missing, or already-open resource.

### Status
### Details

## Save for *bound* document

Issues the save command to an editor.

Pre-validates the editor actually has an open document and that it is bound.

### Evidence to retain

- The exact save route, its request and response shape, and the document
  target it consumes.
- The binding, tab-selection, and path preconditions that make the route
  modal-free or safe to call.
- The proof of persistence: file or bundle postcondition, dirty-state change,
  and behavior when Save is repeated.
- Every modal that can still occur despite prevalidation, with its profile,
  correlation rule, and safe interruption outcome.

### Status
### Details

## Save As for *bound* document

Issues the save as command to an editor.

Pre-validates the editor actually has an open document and that it is bound.

### Evidence to retain

- The full bound-document Save As recipe: native operation or host-side
  composition, source and destination identities, and required ordering.
- Every copied, generated, omitted, or registered artifact, including sidecars
  and metadata/GUID rules.
- The resulting document target after the operation and whether it replaces,
  renames, or adds a tab/window.
- Modal and collision risks, their safe cancellation path, and the source and
  destination postconditions on success and failure.

### Status
### Details

## Save As for *unbound* document

Assigns a path to an already-authored unbound document without losing its
in-memory content. This is distinct from opening an already-bound document:
the authored buffer must remain the source of truth.

Classify this section explicitly as `done`, `n/a`, or `will not implement`.
When it will not be implemented, explain the missing native route and record
how the caller reports the document instead. Do not leave a rejected UIA
picker-completion route described as pending work.

### Evidence to retain

- Whether an authored unbound document can occur and the exact identity that
  distinguishes it from a pristine placeholder.
- A proven preservation route, if one exists: target path, binding order,
  native or host operation, and proof that authored in-memory content reaches
  the destination.
- If unsupported, the missing native route, unsafe operations that trigger a
  modal or discard content, caller-visible report payload, and the evidence
  needed to reconsider the decision.
- The Save As modal profile and safe cancellation postcondition whenever the
  editor can invoke its picker.

### Status
### Details

## Graceful Close

Issue a close command to an editor. This may trigger either modal.

Validates that editor is open and skips if it is not open.

### Evidence to retain

- The exact close route, response semantics, and whether its return value
  proves that the editor surface actually closed.
- Preconditions and state-specific behavior for clean, bound-dirty, and
  unbound-dirty documents.
- The closed-surface postcondition and any retained module presence, document
  binding, or process state after close.
- Every modal sequence that can interrupt graceful close and the point at
  which a caller must switch to an explicit modal-resolution or emergency
  path.

### Status
### Details

## Close and Discard Unsaved

This does not mean to force kill the workbench.

Issue a close command to an editor. If either modal is triggered, dismiss it
and discard unsaved documents.

Reuses graceful close.

Validates that editor is open and skips if it is not open.

### Evidence to retain

- The pre-close dirty-document snapshot and all identity required to attribute
  a prompt: PID, editor HWND, resource path, and tab identity where
  applicable.
- The watch baseline captured before issuing close, the owned or ownerless
  modal correlation rule, and any multi-prompt ordering or elimination rule.
- The exact discard control profile, dismissal check, and resulting editor,
  document, and on-disk postcondition.
- The behavior for unbound documents, Save As interruptions, unknown modal
  shapes, and force kill; explicitly distinguish any process-wide fallback
  from a successful editor-scoped discard.


### Status
### Details
