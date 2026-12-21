//! The parser and runner shared by the Workbench binary and its callers.

use std::{
    fmt::Write as _,
    io,
    num::{NonZeroU16, NonZeroU32},
    path::{Path, PathBuf},
    sync::OnceLock,
    time::Duration,
};

use crate::{
    ChangeErr, CrashWatch, EditorCloseOutcome, EditorCloseTarget, EditorInventory,
    EditorInventoryTarget, EntityList, EntityPropertyKey, InspectErr, LayerLock, Outcome,
    ParticleEditorStatus, ParticleOpenErr, ParticleSaveAsErr, ParticleSaveAsOutcome, PlayOutcome,
    RadiusFilter, RegisterResourceErr, ResourceRead, ResourceRegistered, ResourceSearch,
    SaveAllErr, SaveAllOutcome, ScriptReloadErr, ScriptReloadOutcome, TraceShape, TraceTarget,
    WbClient, WorkbenchCloseErr, WorkbenchCloseOutcome, WorkbenchCrash, WorkbenchInspection,
    WorldSaveStatusErr, WorldTrace,
};
use clap::{Parser, Subcommand, ValueEnum};
use serde::Serialize;
use thiserror::Error;

#[derive(Parser)]
#[command(about = "Inspect and operate a local Arma Reforger Workbench session")]
pub struct Cli {
    /// PID of the Workbench process.
    #[arg(long)]
    pid: NonZeroU32,

    /// Explicit IPv4 loopback NET API port of that process.
    #[arg(long)]
    port: NonZeroU16,

    /// Expected loaded add-on ID.
    #[arg(long)]
    project_id: String,

    /// Workbench project's .gproj file.
    #[arg(long)]
    gproj: PathBuf,

    #[command(subcommand)]
    command: Command,

    /// The command's report as a JSON object.
    #[arg(skip)]
    report: OnceLock<String>,
}

#[derive(Subcommand)]
enum Command {
    /// Report Workbench and World Editor readiness and loaded project IDs.
    Status,
    /// Inspect resource metadata or report why it was unavailable.
    ResourceInfo {
        /// Absolute project path, project-relative path, or engine resource name.
        address: String,
    },
    /// List the resources the project loads that match every filter, sorted by path.
    Resources(ResourceSearch),
    /// Register loose project files in one Workbench call and verify each resource identity.
    RegisterResource {
        /// Absolute or project-relative paths to loose files such as .et, .ptc, .emat, .fbx or .png.
        #[arg(required = true)]
        path: Vec<PathBuf>,
        #[command(flatten)]
        wait: ResultWait,
    },
    /// Rebuild a registered project model using its import settings.
    RebuildResource {
        /// Absolute or project-relative path to the .fbx source.
        path: PathBuf,
        #[command(flatten)]
        wait: ResultWait,
    },
    /// Inspect the selected editor's visible document state.
    EditorStatus {
        #[arg(value_enum)]
        editor: Editor,
    },
    /// Bind a registered effect in a pristine Particle Editor.
    ParticleOpen {
        /// Absolute or project-relative path to an existing .ptc file.
        path: PathBuf,
    },
    /// Save the dirty unnamed Particle effect to a fresh project path.
    ParticleSaveAs {
        /// Absolute or project-relative .ptc destination with an existing parent directory.
        destination: PathBuf,
    },
    /// Inspect the current evidence for an interrupted or unresolved Particle save.
    ParticleSaveStatus,
    /// Inspect the recorded file evidence for an interrupted or unresolved World save.
    WorldSaveStatus,
    /// Save the supported dirty editors and verify their files.
    SaveAll,
    /// Verify saves before requesting a native Workbench exit.
    Close,
    /// Verify saves before closing only the selected editor.
    CloseEditor {
        #[arg(value_enum)]
        editor: CloseEditor,
    },
    /// Compile saved scripts with the engine's native validator.
    ValidateScripts {
        /// Engine script configuration, for example PC.
        configuration: String,
    },
    /// Verify saves, compile scripts, and reload Workbench on the same process.
    ReloadScripts {
        /// Engine script configuration used for validation, for example PC.
        configuration: String,
    },
    /// Verify saves before starting Play in the named World.
    Play {
        /// Play in full screen.
        #[arg(long)]
        full_screen: bool,
    },
    /// Return Workbench from Play to edit mode.
    StopPlay,
    /// Create one entity from a prefab in the current layer of the open World.
    EntityCreate {
        /// The prefab's resource name, `{GUID}path`.
        prefab: String,
        #[arg(long, default_value_t = 0.0, allow_negative_numbers = true)]
        x: f32,
        #[arg(long, default_value_t = 0.0, allow_negative_numbers = true)]
        y: f32,
        #[arg(long, default_value_t = 0.0, allow_negative_numbers = true)]
        z: f32,
        /// World Editor names the entity when this is empty.
        #[arg(long, default_value = "")]
        name: String,
    },
    /// Delete one entity of the open World by the id World Editor gave it.
    EntityDelete { id: String },
    /// List matching World Editor entities in editor order.
    EntityList(EntityList),
    #[command(flatten)]
    Property(EntityPropertyCommand),
    #[command(flatten)]
    EditEntity(EntityEditCommand),
    #[command(flatten)]
    World(WorldCommand),
}

#[derive(Subcommand)]
enum WorldQueryCommand {
    /// List editor entities touching a sphere and count matches without an editor id.
    WorldQueryRadius {
        /// World coordinates as "X Y Z" in metres.
        #[arg(value_parser = coordinates, allow_hyphen_values = true)]
        center: [f32; 3],
        #[arg(allow_negative_numbers = true)]
        radius: f32,
        /// Maximum rows to return, from 1 to 100.
        #[arg(
            long,
            value_parser = |value: &str| value.parse::<u32>().map_err(|_| "expected a row limit in [1, 100]"),
            allow_negative_numbers = true,
            default_value_t = 50
        )]
        limit: u32,
        #[command(flatten)]
        filter: RadiusFilter,
    },
    /// Sweep a line, sphere or box between two world positions.
    WorldQueryTrace {
        /// Start and end are each "X Y Z" in metres.
        #[arg(value_parser = coordinates, allow_hyphen_values = true)]
        start: [f32; 3],
        #[arg(value_parser = coordinates, allow_hyphen_values = true)]
        end: [f32; 3],
        /// Sweep a sphere of this radius in metres.
        #[arg(long, allow_negative_numbers = true, conflicts_with = "box_min")]
        sphere: Option<f32>,
        /// Local minimum and maximum corners of the swept box.
        #[arg(long, value_parser = coordinates, allow_hyphen_values = true, requires = "box_max")]
        box_min: Option<[f32; 3]>,
        #[arg(long, value_parser = coordinates, allow_hyphen_values = true, requires = "box_min")]
        box_max: Option<[f32; 3]>,
        /// Comma-separated trace targets.
        #[arg(
            long,
            value_enum,
            value_delimiter = ',',
            default_value = "entities,terrain"
        )]
        targets: Vec<TraceTarget>,
        /// Nonzero unsigned physics layer mask.
        #[arg(long)]
        target_layers: Option<NonZeroU32>,
    },
}

fn coordinates(value: &str) -> Result<[f32; 3], &'static str> {
    let mut axes = value.split_whitespace().map(str::parse::<f32>);
    match (axes.next(), axes.next(), axes.next(), axes.next()) {
        (Some(Ok(x)), Some(Ok(y)), Some(Ok(z)), None) => Ok([x, y, z]),
        _ => Err("expected three coordinates as \"X Y Z\""),
    }
}

#[derive(Subcommand)]
enum WorldCommand {
    #[command(flatten)]
    Query(WorldQueryCommand),
    /// Save the open World to a new .ent and keep editing that file.
    WorldSaveAs { destination: PathBuf },
    /// Read one entity of the open World by the id World Editor gave it.
    EntityGet { id: String },
    /// Page through the World Editor selection in selection order.
    SelectionGet {
        #[arg(long, default_value_t = 0)]
        offset: u32,
        #[arg(long, default_value_t = 50)]
        limit: usize,
    },
    /// Replace the selection with these editor ids, or clear it with no ids.
    SelectionSet {
        #[arg(value_name = "ID")]
        ids: Vec<String>,
    },
    /// List the component classes on an entity by its World Editor id.
    ComponentList { id: String },
    /// Add a component of the given class to the entity.
    ComponentAdd { id: String, class: String },
    /// Remove a component of the given class from the entity.
    ComponentRemove { id: String, class: String },
    /// List the layers in each sub-scene of the open World.
    LayerList,
    /// Read a layer in the current or specified sub-scene.
    LayerInfo(LayerAddress),
    /// Lock this layer in the current or specified sub-scene.
    LayerLock(LayerAddress),
    /// Unlock this layer in the current or specified sub-scene.
    LayerUnlock(LayerAddress),
    /// Read the active sub-scene and layer id.
    LayerActive,
    /// Make a layer active in the World Editor.
    LayerActivate(LayerAddress),
    /// Read the terrain bounds, heightmap resolution and cell size.
    TerrainBounds,
    /// Read the terrain surface height at X, Z in metres.
    TerrainHeight {
        #[arg(allow_negative_numbers = true)]
        x: f32,
        #[arg(allow_negative_numbers = true)]
        z: f32,
    },
    /// Read the heightmap points inside a square centred on X, Z in metres.
    TerrainSample {
        #[arg(allow_negative_numbers = true)]
        x: f32,
        #[arg(allow_negative_numbers = true)]
        z: f32,
        #[arg(allow_negative_numbers = true)]
        half_extent: f32,
        /// Take every Nth heightmap point, counted from the terrain minimum.
        #[arg(long, default_value = "1")]
        step: NonZeroU16,
    },
}

#[derive(clap::Args)]
struct ResultWait {
    /// Seconds to wait for Workbench to finish. A longer import or build ends unresolved.
    #[arg(long, default_value = "30", value_name = "SECONDS")]
    timeout: NonZeroU32,
}

impl ResultWait {
    fn duration(&self) -> Duration {
        Duration::from_secs(self.timeout.get().into())
    }
}

#[derive(clap::Args)]
struct LayerAddress {
    layer_id: u32,
    #[arg(long)]
    sub_scene: Option<u32>,
}

#[derive(Subcommand)]
enum EntityPropertyCommand {
    /// List the properties on an entity or container.
    #[command(name = "entity-properties")]
    List {
        id: String,
        #[arg(long, default_value = "")]
        path: String,
    },
    /// Read the value and origin of a property.
    #[command(name = "entity-property-get")]
    Get(EntityPropertyKey),
    /// Author a property value, optionally checking its observed value first.
    #[command(name = "entity-property-set")]
    Set {
        #[command(flatten)]
        member: EntityPropertyKey,
        #[arg(allow_hyphen_values = true)]
        value: String,
        #[arg(long, allow_hyphen_values = true)]
        expected_value: Option<String>,
    },
    /// Clear the direct override on a property.
    #[command(name = "entity-property-clear")]
    Clear(EntityPropertyKey),
    /// List the classes in an object array in editor order.
    #[command(name = "entity-array-items")]
    ArrayItems(EntityPropertyKey),
    /// Append an object, or insert it at a zero-based index.
    #[command(name = "entity-array-add")]
    ArrayAdd(EntityClass),
    /// Remove one object at a zero-based index.
    #[command(name = "entity-array-remove")]
    ArrayRemove {
        #[command(flatten)]
        member: EntityPropertyKey,
        index: usize,
    },
    /// Change the class of an object property or an indexed array member.
    #[command(name = "entity-object-class-set")]
    ObjectClassSet(EntityClass),
    /// Read the runtime world position and angles.
    #[command(name = "entity-world-transform")]
    WorldTransform { id: String },
}

#[derive(clap::Args)]
struct EntityClass {
    #[command(flatten)]
    member: EntityPropertyKey,
    class_name: String,
    #[arg(long)]
    index: Option<usize>,
}

#[derive(Subcommand)]
enum EntityEditCommand {
    /// Clone this entity and its children onto the active layer. Omit the name for an unnamed clone.
    #[command(name = "entity-duplicate")]
    Duplicate {
        id: String,
        #[arg(long, default_value = "")]
        name: String,
    },
    /// Give the entity a new name.
    #[command(name = "entity-rename")]
    Rename { id: String, name: String },
    /// Set the entity's authored local coordinates.
    #[command(name = "entity-move")]
    Move(EntityTransform),
    /// Set the entity's authored X/Y/Z angles in degrees.
    #[command(name = "entity-rotate")]
    Rotate(EntityTransform),
    /// Put the entity under another one, keeping its local coordinates and angles.
    #[command(name = "entity-reparent")]
    Reparent { id: String, parent_id: String },
}

#[derive(clap::Args)]
struct EntityTransform {
    id: String,
    #[arg(allow_negative_numbers = true)]
    x: f32,
    #[arg(allow_negative_numbers = true)]
    y: f32,
    #[arg(allow_negative_numbers = true)]
    z: f32,
}

#[derive(Clone, Copy, ValueEnum)]
enum CloseEditor {
    Particle,
    World,
    Animation,
    Audio,
    Behavior,
    Localization,
    ProceduralAnimation,
    Script,
}

impl From<CloseEditor> for EditorCloseTarget {
    fn from(editor: CloseEditor) -> Self {
        match editor {
            CloseEditor::Particle => Self::Particle,
            CloseEditor::World => Self::World,
            CloseEditor::Animation => Self::Animation,
            CloseEditor::Audio => Self::Audio,
            CloseEditor::Behavior => Self::Behavior,
            CloseEditor::Localization => Self::Localization,
            CloseEditor::ProceduralAnimation => Self::ProceduralAnimation,
            CloseEditor::Script => Self::Script,
        }
    }
}

enum SaveOperation<'a> {
    ParticleSaveAs(&'a Path),
    SaveAll,
    Close,
    CloseEditor(EditorCloseTarget),
    ReloadScripts(&'a str),
    Play(bool),
    StopPlay,
}

#[derive(Clone, Copy, ValueEnum)]
enum Editor {
    All,
    ResourceManager,
    World,
    Animation,
    Audio,
    Behavior,
    Localization,
    Particle,
    ProceduralAnimation,
    Script,
}

#[derive(Debug, Error)]
enum CliErr {
    #[error(transparent)]
    Inspect(#[from] InspectErr),
    #[error(transparent)]
    ParticleOpen(#[from] ParticleOpenErr),
    #[error(transparent)]
    ParticleSaveAs(#[from] ParticleSaveAsErr),
    #[error(transparent)]
    WorldSaveStatus(#[from] WorldSaveStatusErr),
    #[error(transparent)]
    SaveAll(#[from] SaveAllErr),
    #[error(transparent)]
    Close(#[from] WorkbenchCloseErr),
    #[error(transparent)]
    ScriptReload(#[from] ScriptReloadErr),
    #[error(transparent)]
    RegisterResource(#[from] RegisterResourceErr),
    #[error(transparent)]
    Change(#[from] ChangeErr),
    #[error("could not start the NET API runtime: {0}")]
    Runtime(io::Error),
    #[error("could not encode result JSON: {0}")]
    Encode(#[from] serde_json::Error),
}

#[derive(Serialize)]
struct Report<'a, R> {
    pid: NonZeroU32,
    port: NonZeroU16,
    project_id: &'a str,
    result: R,
}

pub struct CliOutput {
    pub stdout: Option<String>,
    pub stderr: String,
    pub success: bool,
}

impl Cli {
    /// The native compiler configuration for commands that can return script diagnostics.
    #[must_use]
    pub fn script_configuration(&self) -> Option<&str> {
        match &self.command {
            Command::ValidateScripts { configuration }
            | Command::ReloadScripts { configuration } => Some(configuration),
            _ => None,
        }
    }

    #[must_use]
    pub const fn changes_workbench(&self) -> bool {
        use Command::{EditEntity, Property, World};
        match &self.command {
            Command::Status
            | Command::ResourceInfo { .. }
            | Command::Resources(_)
            | Command::EditorStatus { .. }
            | Command::ValidateScripts { .. }
            | Command::EntityList(_)
            | Property(
                EntityPropertyCommand::List { .. }
                | EntityPropertyCommand::Get(_)
                | EntityPropertyCommand::ArrayItems(_)
                | EntityPropertyCommand::WorldTransform { .. },
            )
            | World(
                WorldCommand::Query(
                    WorldQueryCommand::WorldQueryRadius { .. }
                    | WorldQueryCommand::WorldQueryTrace { .. },
                )
                | WorldCommand::EntityGet { .. }
                | WorldCommand::SelectionGet { .. }
                | WorldCommand::ComponentList { .. }
                | WorldCommand::LayerList
                | WorldCommand::LayerInfo(_)
                | WorldCommand::LayerActive
                | WorldCommand::TerrainBounds
                | WorldCommand::TerrainHeight { .. }
                | WorldCommand::TerrainSample { .. },
            ) => false,
            Command::RegisterResource { .. }
            | Command::RebuildResource { .. }
            | Command::ParticleOpen { .. }
            | Command::ParticleSaveAs { .. }
            | Command::ParticleSaveStatus
            | Command::WorldSaveStatus
            | Command::SaveAll
            | Command::Close
            | Command::CloseEditor { .. }
            | Command::ReloadScripts { .. }
            | Command::Play { .. }
            | Command::StopPlay
            | Command::EntityCreate { .. }
            | Command::EntityDelete { .. }
            | Property(
                EntityPropertyCommand::Set { .. }
                | EntityPropertyCommand::Clear(_)
                | EntityPropertyCommand::ArrayAdd(_)
                | EntityPropertyCommand::ArrayRemove { .. }
                | EntityPropertyCommand::ObjectClassSet(_),
            )
            | EditEntity(
                EntityEditCommand::Duplicate { .. }
                | EntityEditCommand::Rename { .. }
                | EntityEditCommand::Move(_)
                | EntityEditCommand::Rotate(_)
                | EntityEditCommand::Reparent { .. },
            )
            | World(
                WorldCommand::WorldSaveAs { .. }
                | WorldCommand::SelectionSet { .. }
                | WorldCommand::ComponentAdd { .. }
                | WorldCommand::ComponentRemove { .. }
                | WorldCommand::LayerLock(_)
                | WorldCommand::LayerUnlock(_)
                | WorldCommand::LayerActivate(_),
            ) => true,
        }
    }

    /// Run on a blocking thread. The returned streams include the binary's line endings.
    #[must_use]
    pub fn run(self) -> CliOutput {
        let watch = CrashWatch::begin(self.pid, self.port);
        let succeeded = tokio::runtime::Builder::new_current_thread()
            .enable_all()
            .build()
            .map_err(CliErr::Runtime)
            .and_then(|runtime| runtime.block_on(self.execute()));
        let mut stderr = String::new();
        let crash = watch.finish().unwrap_or_else(|error| {
            let _ = writeln!(
                stderr,
                "enfusion-workbench: could not check for a crashed Workbench: {error}"
            );
            None
        });
        if let Err(error) = &succeeded {
            let _ = writeln!(stderr, "enfusion-workbench: {error}");
        }
        let stdout = self.finish_report(crash.as_ref()).unwrap_or_else(|error| {
            let _ = writeln!(stderr, "enfusion-workbench: {error}");
            None
        });
        CliOutput {
            stdout,
            success: matches!(succeeded, Ok(true)) && crash.is_none() && stderr.is_empty(),
            stderr,
        }
    }

    async fn execute(&self) -> Result<bool, CliErr> {
        let client = WbClient::new(None, Some(self.port.get()), None);
        Ok(match &self.command {
            Command::Status => {
                self.record_result(self.inspect(&client).await?.status().await?)?;
                true
            }
            Command::ResourceInfo { address } => {
                let result = self.inspect(&client).await?.resource_info(address).await?;
                let readable = matches!(result, ResourceRead::Readable { .. });
                self.record_result(result)?;
                readable
            }
            Command::Resources(search) => self.resources(&client, search).await?,
            Command::RegisterResource { path, wait } => {
                self.register_resources(&client, path, wait).await?
            }
            Command::RebuildResource { path, wait } => {
                let inspection = self.inspect_for_change(&client).await?;
                let result = inspection.rebuild_resource(path, wait.duration()).await?;
                self.record_outcome(result)?
            }
            Command::EditorStatus { editor } => self.editor_status(&client, *editor).await?,
            Command::ParticleOpen { path } => self.record_outcome(
                self.inspect_for_change(&client)
                    .await?
                    .particle_open(path)
                    .await?,
            )?,
            Command::ParticleSaveAs { destination } => {
                self.save_command(&client, SaveOperation::ParticleSaveAs(destination))
                    .await?
            }
            Command::ParticleSaveStatus => {
                assert!(
                    self.changes_workbench(),
                    "settling a save may remove its record"
                );
                let result = client
                    .particle_save_status(self.pid, &self.project_id, &self.gproj)
                    .await?;
                self.record_result(result)?;
                true
            }
            Command::WorldSaveStatus => {
                assert!(
                    self.changes_workbench(),
                    "settling a save may remove its record"
                );
                let result = client
                    .world_save_status(self.pid, &self.project_id, &self.gproj)
                    .await?;
                self.record_result(result)?;
                true
            }
            Command::SaveAll => self.save_command(&client, SaveOperation::SaveAll).await?,
            Command::Close => self.save_command(&client, SaveOperation::Close).await?,
            Command::CloseEditor { editor } => {
                self.save_command(&client, SaveOperation::CloseEditor((*editor).into()))
                    .await?
            }
            Command::ValidateScripts { configuration } => {
                let result = self
                    .inspect(&client)
                    .await?
                    .validate_scripts(configuration, Duration::from_mins(5))
                    .await?;
                let success = result.success;
                self.record_result(result)?;
                success
            }
            Command::ReloadScripts { configuration } => {
                self.save_command(&client, SaveOperation::ReloadScripts(configuration))
                    .await?
            }
            Command::Play { full_screen } => {
                self.save_command(&client, SaveOperation::Play(*full_screen))
                    .await?
            }
            Command::StopPlay => self.save_command(&client, SaveOperation::StopPlay).await?,
            Command::EntityCreate {
                prefab,
                x,
                y,
                z,
                name,
            } => {
                self.entity_create(&client, prefab, [*x, *y, *z], name)
                    .await?
            }
            Command::EntityDelete { id } => self.entity_delete(&client, id).await?,
            Command::EntityList(list) => self.entity_list(&client, list).await?,
            Command::Property(property) => self.entity_property(&client, property).await?,
            Command::EditEntity(edit) => self.edit_entity(&client, edit).await?,
            Command::World(command) => self.world(&client, command).await?,
        })
    }

    async fn world_query(
        &self,
        client: &WbClient,
        command: &WorldQueryCommand,
    ) -> Result<bool, CliErr> {
        let inspection = self.inspect(client).await?;
        match command {
            WorldQueryCommand::WorldQueryRadius {
                center,
                radius,
                limit,
                filter,
            } => self.record_outcome(
                inspection
                    .world_query_radius(*center, *radius, *limit, filter)
                    .await
                    .map_err(InspectErr::from)?,
            ),
            WorldQueryCommand::WorldQueryTrace {
                start,
                end,
                sphere,
                box_min,
                box_max,
                targets,
                target_layers,
            } => {
                let shape = match (*sphere, box_min.zip(*box_max)) {
                    (Some(radius), _) => TraceShape::sphere(radius),
                    (None, Some((min, max))) => TraceShape::box_bounds(min, max),
                    (None, None) => Ok(TraceShape::LINE),
                };
                let result = match shape {
                    Ok(shape) => inspection
                        .world_query_trace(*start, *end, shape, targets, *target_layers)
                        .await
                        .map_err(InspectErr::from)?,
                    Err(refusal) => Outcome::<WorldTrace>::NotDone(refusal),
                };
                self.record_outcome(result)
            }
        }
    }

    async fn world(&self, client: &WbClient, command: &WorldCommand) -> Result<bool, CliErr> {
        match command {
            WorldCommand::Query(command) => self.world_query(client, command).await,
            WorldCommand::WorldSaveAs { destination } => {
                self.world_save_as(client, destination).await
            }
            WorldCommand::EntityGet { id } => self.entity_get(client, id).await,
            WorldCommand::SelectionGet { offset, limit } => self.record_outcome(
                self.inspect(client)
                    .await?
                    .selection_get(*offset, *limit)
                    .await
                    .map_err(InspectErr::from)?,
            ),
            WorldCommand::SelectionSet { ids } => self.record_outcome(
                self.inspect_for_change(client)
                    .await?
                    .selection_set(ids)
                    .await?,
            ),
            WorldCommand::TerrainBounds => self.record_outcome(
                self.inspect(client)
                    .await?
                    .terrain_bounds()
                    .await
                    .map_err(InspectErr::from)?,
            ),
            WorldCommand::TerrainHeight { x, z } => self.record_outcome(
                self.inspect(client)
                    .await?
                    .terrain_height(*x, *z)
                    .await
                    .map_err(InspectErr::from)?,
            ),
            WorldCommand::TerrainSample {
                x,
                z,
                half_extent,
                step,
            } => self.record_outcome(
                self.inspect(client)
                    .await?
                    .terrain_sample(*x, *z, *half_extent, *step)
                    .await
                    .map_err(InspectErr::from)?,
            ),
            WorldCommand::LayerList => self.record_outcome(
                self.inspect(client)
                    .await?
                    .layer_list()
                    .await
                    .map_err(InspectErr::from)?,
            ),
            WorldCommand::LayerInfo(layer) => self.record_outcome(
                self.inspect(client)
                    .await?
                    .layer_info(layer.layer_id, layer.sub_scene)
                    .await
                    .map_err(InspectErr::from)?,
            ),
            WorldCommand::LayerActivate(layer) => self.record_outcome(
                self.inspect_for_change(client)
                    .await?
                    .activate_layer(layer.layer_id, layer.sub_scene)
                    .await?,
            ),
            WorldCommand::LayerLock(layer) => {
                self.layer_lock(client, layer, LayerLock::Locked).await
            }
            WorldCommand::LayerUnlock(layer) => {
                self.layer_lock(client, layer, LayerLock::Unlocked).await
            }
            WorldCommand::LayerActive => self.record_outcome(
                self.inspect(client)
                    .await?
                    .layer_active()
                    .await
                    .map_err(InspectErr::from)?,
            ),
            WorldCommand::ComponentList { id } => self.record_outcome(
                self.inspect(client)
                    .await?
                    .component_list(id)
                    .await
                    .map_err(InspectErr::from)?,
            ),
            WorldCommand::ComponentAdd { id, class } => self.record_outcome(
                self.inspect_for_change(client)
                    .await?
                    .component_add(id, class)
                    .await?,
            ),
            WorldCommand::ComponentRemove { id, class } => self.record_outcome(
                self.inspect_for_change(client)
                    .await?
                    .component_remove(id, class)
                    .await?,
            ),
        }
    }

    async fn layer_lock(
        &self,
        client: &WbClient,
        layer: &LayerAddress,
        state: LayerLock,
    ) -> Result<bool, CliErr> {
        self.record_outcome(
            self.inspect_for_change(client)
                .await?
                .set_layer_lock(layer.layer_id, layer.sub_scene, state)
                .await?,
        )
    }

    async fn entity_property(
        &self,
        client: &WbClient,
        command: &EntityPropertyCommand,
    ) -> Result<bool, CliErr> {
        match command {
            EntityPropertyCommand::List { id, path } => self.record_outcome(
                self.inspect(client)
                    .await?
                    .entity_properties(id, path)
                    .await
                    .map_err(InspectErr::from)?,
            ),
            EntityPropertyCommand::Get(member) => self.record_outcome(
                self.inspect(client)
                    .await?
                    .entity_property_get(member)
                    .await
                    .map_err(InspectErr::from)?,
            ),
            EntityPropertyCommand::Set {
                member,
                value,
                expected_value,
            } => self.record_outcome(
                self.inspect_for_change(client)
                    .await?
                    .entity_property_set(member, value, expected_value.as_deref())
                    .await?,
            ),
            EntityPropertyCommand::ArrayItems(member) => self.record_outcome(
                self.inspect(client)
                    .await?
                    .entity_array_items(member)
                    .await
                    .map_err(InspectErr::from)?,
            ),
            EntityPropertyCommand::ArrayAdd(args) => self.record_outcome(
                self.inspect_for_change(client)
                    .await?
                    .entity_array_add(&args.member, &args.class_name, args.index)
                    .await?,
            ),
            EntityPropertyCommand::ArrayRemove { member, index } => self.record_outcome(
                self.inspect_for_change(client)
                    .await?
                    .entity_array_remove(member, *index)
                    .await?,
            ),
            EntityPropertyCommand::ObjectClassSet(args) => self.record_outcome(
                self.inspect_for_change(client)
                    .await?
                    .entity_object_class_set(&args.member, &args.class_name, args.index)
                    .await?,
            ),
            EntityPropertyCommand::WorldTransform { id } => self.record_outcome(
                self.inspect(client)
                    .await?
                    .entity_world_transform(id)
                    .await
                    .map_err(InspectErr::from)?,
            ),
            EntityPropertyCommand::Clear(member) => self.record_outcome(
                self.inspect_for_change(client)
                    .await?
                    .entity_property_clear(member)
                    .await?,
            ),
        }
    }

    fn record_outcome<T: Serialize>(&self, result: Outcome<T>) -> Result<bool, CliErr> {
        let done = result.is_done();
        self.record_result(result)?;
        Ok(done)
    }

    async fn save_command(
        &self,
        client: &WbClient,
        operation: SaveOperation<'_>,
    ) -> Result<bool, CliErr> {
        let mut inspection = self.inspect_for_change(client).await?;
        Ok(match operation {
            SaveOperation::ParticleSaveAs(destination) => {
                let result = inspection.particle_save_as(destination).await?;
                let saved = matches!(result, ParticleSaveAsOutcome::Saved { .. });
                self.record_result(result)?;
                saved
            }
            SaveOperation::SaveAll => {
                let result = inspection.save_all().await?;
                let saved = matches!(result, SaveAllOutcome::ObservedEditorsSaved { .. });
                self.record_result(result)?;
                saved
            }
            SaveOperation::Close => {
                let result = inspection.close_after_save().await?;
                let exited = matches!(result, WorkbenchCloseOutcome::Exited { .. });
                self.record_result(result)?;
                exited
            }
            SaveOperation::CloseEditor(editor) => {
                let result = inspection.close_editor_after_save(editor).await?;
                let closed = matches!(result, EditorCloseOutcome::Closed { .. });
                self.record_result(result)?;
                closed
            }
            SaveOperation::ReloadScripts(configuration) => {
                let result = inspection.reload_scripts_after_save(configuration).await?;
                let reloaded = matches!(result, ScriptReloadOutcome::Reloaded { .. });
                self.record_result(result)?;
                reloaded
            }
            SaveOperation::Play(full_screen) => {
                let result = inspection.play_after_save(full_screen).await?;
                let playing = matches!(result, PlayOutcome::Playing { .. });
                self.record_result(result)?;
                playing
            }
            SaveOperation::StopPlay => {
                let result = inspection.stop_play().await?;
                let stopped = result.is_done();
                self.record_result(result)?;
                stopped
            }
        })
    }

    async fn entity_create(
        &self,
        client: &WbClient,
        prefab: &str,
        position: [f32; 3],
        name: &str,
    ) -> Result<bool, CliErr> {
        let result = self
            .inspect_for_change(client)
            .await?
            .entity_create(prefab, position, name)
            .await?;
        let created = result.is_done();
        self.record_result(result)?;
        Ok(created)
    }

    async fn entity_delete(&self, client: &WbClient, id: &str) -> Result<bool, CliErr> {
        let result = self
            .inspect_for_change(client)
            .await?
            .entity_delete(id)
            .await?;
        let deleted = result.is_done();
        self.record_result(result)?;
        Ok(deleted)
    }

    async fn register_resources(
        &self,
        client: &WbClient,
        paths: &[PathBuf],
        wait: &ResultWait,
    ) -> Result<bool, CliErr> {
        let inspection = self.inspect_for_change(client).await?;
        let result = inspection
            .register_resources(paths, wait.duration())
            .await?;
        let registered = matches!(result, Outcome::Done(ResourceRegistered::Registered { .. }));
        self.record_result(result)?;
        Ok(registered)
    }

    async fn world_save_as(&self, client: &WbClient, destination: &Path) -> Result<bool, CliErr> {
        let inspection = self.inspect_for_change(client).await?;
        self.record_outcome(inspection.world_save_as(destination).await?)
    }

    async fn entity_get(&self, client: &WbClient, id: &str) -> Result<bool, CliErr> {
        let inspection = self.inspect(client).await?;
        let result = inspection.entity(id).await.map_err(InspectErr::from)?;
        let found = result.is_done();
        self.record_result(result)?;
        Ok(found)
    }

    async fn resources(&self, client: &WbClient, search: &ResourceSearch) -> Result<bool, CliErr> {
        let inspection = self.inspect(client).await?;
        let result = inspection
            .resource_search(search)
            .await
            .map_err(InspectErr::from)?;
        let listed = result.is_done();
        self.record_result(result)?;
        Ok(listed)
    }

    async fn entity_list(&self, client: &WbClient, list: &EntityList) -> Result<bool, CliErr> {
        let inspection = self.inspect(client).await?;
        let result = inspection
            .entity_list(list)
            .await
            .map_err(InspectErr::from)?;
        let listed = result.is_done();
        self.record_result(result)?;
        Ok(listed)
    }

    async fn edit_entity(
        &self,
        client: &WbClient,
        edit: &EntityEditCommand,
    ) -> Result<bool, CliErr> {
        let inspection = self.inspect_for_change(client).await?;
        let result = match edit {
            EntityEditCommand::Duplicate { id, name } => {
                return self.record_outcome(inspection.entity_duplicate(id, name).await?);
            }
            EntityEditCommand::Rename { id, name } => inspection.entity_rename(id, name).await?,
            EntityEditCommand::Move(EntityTransform { id, x, y, z }) => {
                inspection.entity_move(id, [*x, *y, *z]).await?
            }
            EntityEditCommand::Rotate(EntityTransform { id, x, y, z }) => {
                inspection.entity_rotate(id, [*x, *y, *z]).await?
            }
            EntityEditCommand::Reparent { id, parent_id } => {
                inspection.entity_reparent(id, parent_id).await?
            }
        };
        let done = result.is_done();
        self.record_result(result)?;
        Ok(done)
    }

    async fn editor_status(&self, client: &WbClient, editor: Editor) -> Result<bool, CliErr> {
        let inspection = self.inspect(client).await?;
        let target = match editor {
            Editor::All => {
                let result = inspection.workbench_editor_inventory().await?;
                let observed = result.all_editors_observed();
                self.record_result(result)?;
                return Ok(observed);
            }
            Editor::ResourceManager => {
                let result = inspection.resource_manager_inventory().await?;
                let available = result.manager_available();
                self.record_result(result)?;
                return Ok(available);
            }
            Editor::Particle => {
                let result = inspection.particle_editor().await?;
                let observed = !matches!(result, ParticleEditorStatus::Inconclusive { .. });
                self.record_result(result)?;
                return Ok(observed);
            }
            Editor::World => EditorInventoryTarget::World,
            Editor::Animation => EditorInventoryTarget::Animation,
            Editor::Audio => EditorInventoryTarget::Audio,
            Editor::Behavior => EditorInventoryTarget::Behavior,
            Editor::Localization => EditorInventoryTarget::Localization,
            Editor::ProceduralAnimation => EditorInventoryTarget::ProceduralAnimation,
            Editor::Script => EditorInventoryTarget::Script,
        };
        let result = inspection.editor_inventory(target).await?;
        let observed = !matches!(result, EditorInventory::Inconclusive { .. });
        self.record_result(result)?;
        Ok(observed)
    }

    async fn inspect<'a>(
        &self,
        client: &'a WbClient,
    ) -> Result<WorkbenchInspection<'a>, InspectErr> {
        assert!(!self.changes_workbench(), "a read must use read admission");
        client
            .inspect_project(self.pid, &self.project_id, &self.gproj)
            .await
    }

    async fn inspect_for_change<'a>(
        &self,
        client: &'a WbClient,
    ) -> Result<WorkbenchInspection<'a>, ParticleSaveAsErr> {
        assert!(
            self.changes_workbench(),
            "changing a Workbench requires control"
        );
        client
            .inspect_project_for_change(self.pid, &self.project_id, &self.gproj)
            .await
    }

    fn record_result<R: Serialize>(&self, result: R) -> Result<(), CliErr> {
        let recorded = self.report.set(serde_json::to_string(&Report {
            pid: self.pid,
            port: self.port,
            project_id: &self.project_id,
            result,
        })?);
        debug_assert!(recorded.is_ok(), "a command reports one result");
        Ok(())
    }

    fn finish_report(mut self, crash: Option<&WorkbenchCrash>) -> Result<Option<String>, CliErr> {
        if self.report.get().is_none() && crash.is_some() {
            self.record_result(())?;
        }
        let Some(mut line) = self.report.take() else {
            return Ok(None);
        };
        if let Some(crash) = crash {
            // Append to the encoded object to preserve the CLI's field order.
            line.pop();
            line.push_str(",\"workbench_crash\":");
            line.push_str(&serde_json::to_string(crash)?);
            line.push('}');
        }
        line.push('\n');
        Ok(Some(line))
    }
}
