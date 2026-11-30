[ComponentEditorProps(category: "GameScripted/Mil Slop/Race", description: "The warm-up marker smoke and mortar flare, in white, at both ends of the Finish checkpoint line of the race this entity is beneath, from the race start until teardown.")]
class MS_RaceFinishSmokeModifierComponentClass : MS_RaceModifierComponentClass {}

class MS_RaceFinishSmokeModifierComponent : MS_RaceModifierComponent
{
	[Attribute("100", UIWidgets.EditBox, "Height above each end of the finish line where its flare deploys, in metres.", "1 inf 1", category: "Finish Smoke")]
	float m_fFlareHeight;
}

class MS_RaceFinishSmokeEntityClass : ParticleEffectEntityClass {}

class MS_RaceFinishSmokeEntity : ParticleEffectEntity
{
	void MS_RaceFinishSmokeEntity(IEntitySource src, IEntity parent) { SetEventMask(EntityEvent.INIT); }

	override void EOnInit(IEntity owner)
	{
		if (GetGame().InPlayMode() && RplSession.Mode() != RplMode.Dedicated)
			Play();
	}
}

// Authority only. The smoke belongs to the match's entities; the flares are
// dropped again as each burns out.
class MS_RaceFinishSmoke
{
	protected static const ResourceName SMOKE_PREFAB = "{5280132764FC2B01}Prefabs/Runtime/MS_MarkerSmoke_White.et";

	protected ref array<vector> m_aEnds = {};
	protected ref array<ref MS_TeamMarkerFlare> m_aFlares = {};
	protected float m_fFlareHeight;

	// Succeeds without placing anything when the race has no Finish Smoke or no finish line.
	bool Start(MS_RaceCourseMatchupEntity race, MS_RaceTrack track, MS_MatchEntityRegistry entities, out string failureReason)
	{
		failureReason = "";
		MS_RaceCheckpoint finish = track.GetLine(track.GetLineCount() - 1);
		MS_RaceFinishSmokeModifierComponent settings = MS_RaceFinishSmokeModifierComponent.Cast(
			MS_RaceModifierComponent.Find(race, MS_RaceFinishSmokeModifierComponent));
		if (!finish || !settings) return true;
		m_fFlareHeight = settings.m_fFlareHeight;
		BaseWorld world = GetGame().GetWorld();
		Resource smoke = Resource.Load(SMOKE_PREFAB);
		array<vector> ends = {finish.GetStart(), finish.GetEnd()};
		foreach (vector end : ends)
		{
			end[1] = Math.Max(world.GetSurfaceY(end[0], end[2]), world.GetOceanBaseHeight());
			EntitySpawnParams spawn = new EntitySpawnParams();
			spawn.TransformMode = ETransformMode.WORLD;
			Math3D.MatrixIdentity4(spawn.Transform);
			spawn.Transform[3] = end;
			IEntity entity;
			if (smoke.IsValid()) entity = GetGame().SpawnEntityPrefab(smoke, world, spawn);
			if (!entity || !entities.Adopt(entity, "race_finish_smoke"))
			{
				failureReason = "race could not place its finish smoke";
				return false;
			}
			m_aEnds.Insert(end);
			m_aFlares.Insert(new MS_TeamMarkerFlare());
		}
		Update();
		GetGame().GetCallqueue().CallLater(Update, 250, true);
		return true;
	}

	protected void Update()
	{
		float now = GetGame().GetWorld().GetWorldTime();
		foreach (int index, MS_TeamMarkerFlare flare : m_aFlares)
			flare.Update(m_aEnds[index], 0xFFFFFF, now, m_fFlareHeight);
	}

	void Clear()
	{
		GetGame().GetCallqueue().Remove(Update);
		foreach (MS_TeamMarkerFlare flare : m_aFlares)
			flare.Clear();
		m_aFlares.Clear();
		m_aEnds.Clear();
	}
}
