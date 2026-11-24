// Retain each mesh until its host and attached static physics are deleted.
class RV_BoundaryWallChunkResources
{
	IEntity Surface;
	ref Resource MeshResource;
	bool OuterCollision;
}

// One fully-owned runtime generation. Replacements are assembled beside the
// active generation and committed only after every required channel succeeds.
class RV_BoundaryCurtainGeneration
{
	ref RV_ZoneShape SourceShape;
	vector EffectsCentre;
	// The layout this generation was built from; null when it built nothing.
	// Translation keeps it, so moved walls are still matched against the
	// heights they were built to.
	ref RV_CurtainLayoutResult Layout;
	// All wall and roof chunks, including hidden collision-only hosts.
	ref array<ref RV_BoundaryWallChunkResources> WallChunks = {};
	// Straight visual and collision sections each share a hierarchy transform.
	// Collision commits synchronously; visuals use the native automatic update.
	IEntity WallTranslationRoot;
	IEntity CollisionTranslationRoot;
	// Physics participation of every collision host, by distance to subjects.
	// The curtain component is at the engine's 256 KB class variable limit, so
	// the gate keeps all of its state here.
	ref RV_WallCollisionActivity CollisionActivity;
	ref map<IEntity, ref RV_StraightWallWreckCollisionResources> WreckCollisions = new map<IEntity, ref RV_StraightWallWreckCollisionResources>();
	// Every shadow caster tile is a child of this root, so a straight wall
	// moves them all with one transform. The tiles share one mesh.
	IEntity ShadowCasterTileRoot;
	ref Resource ShadowCasterTileMesh;
	ref array<ref RV_BoundaryProbeVolumeResources> ProbeVolumeResources = {};
	ref RV_ProbeBoundsDebug ProbeBoundsDebug;
	ref array<ref RV_BoundaryOccluderResources> ObjectOccluderResources = {};
	ref array<IEntity> FarShadowProxies = {};
	int ActivePassThroughWalls;
	int ActiveInnerMeshes;
	int ActiveOuterMeshes;
	int ActiveShadowCasterTiles;
	int ActiveProbeVolumes;
	int ActiveInnerOccluders;
	int ActiveOuterOccluders;
	int ActiveOuterCollisionMeshes;
	int ActiveInnerCollisionMeshes;
	int ActiveRoofCollisionMeshes;
	// Whether this generation needed inner or outer wall geometry.
	bool HasInnerGeometry;
	bool HasOuterGeometry;
	// A straight outer wall's ends, kept current by translation.
	vector StraightOuterStart;
	vector StraightOuterEnd;
	int SnapshotSerial = -1;
	// A path zone's moving wall: its own surfaces and translation root beside
	// the zone's walls, built to the same heights, and its soft contact field.
	ref RV_BoundaryCurtainGeneration MovingWall;
	ref RV_WallContact MovingWallContact;
}

// A generation's build steps after its layout resolves. A staged job runs one
// step per frame; the generation commits only after the last.
class RV_CurtainBuildJob
{
	ref RV_BoundaryCurtainGeneration Generation;
	BaseWorld SpawnWorld;
	// Pass-through wall indices, then the later stages, in build order.
	ref array<int> Steps = {};
	int NextStep;
	bool Staged;
	bool NeedsOuterVisual;
	bool NeedsOuterCollision;
	bool NeedsShadowCasterVisual;
	bool NeedsEnvironmentProbe;
	bool RequestedPassThroughVisual;
}
