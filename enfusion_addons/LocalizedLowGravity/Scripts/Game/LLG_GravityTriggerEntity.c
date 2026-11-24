// Internal runtime companion for an authored LLG_LowGravityVolumeComponent.
// It has no physics body. Native periodic queries discover candidates;
// callbacks and cached results maintain membership independently of forces.
[EntityEditorProps(category: "GameScripted/Localized Low Gravity", description: "Internal non-blocking gravity-zone discovery trigger. Place LLG_LowGravityVolume.et instead.")]
class LLG_GravityTriggerEntityClass : ScriptedGameTriggerEntityClass {}

class LLG_GravityTriggerEntity : ScriptedGameTriggerEntity
{
	protected LLG_LowGravityVolumeComponent m_Volume;
	protected ref array<IEntity> m_CachedInside = {};

	override protected void OnInit(IEntity owner)
	{
		EnablePeriodicQueries(false); // The owning component binds after world init.
		SetTraceMask(EQueryEntitiesFlags.ALL);
		AddClassType(GenericEntity);
	}

	void Bind(LLG_LowGravityVolumeComponent volume, float radius, float interval)
	{
		m_Volume = volume;
		SetSphereRadius(radius);
		SetUpdateRate(interval);
		EnablePeriodicQueries(true);
		// Seed authored/spawned-inside occupants and resume an unchanged overlap.
		// This is an initialization query, never a force-update query.
		QueryEntitiesInside();
	}

	void Suspend()
	{
		EnablePeriodicQueries(false);
		m_CachedInside.Clear();
	}

	void Unbind()
	{
		Suspend();
		m_Volume = null;
	}

	override bool ScriptedEntityFilterForQuery(IEntity ent)
	{
		return m_Volume && m_Volume.ResolveTarget(ent) != null;
	}

	override protected void OnActivate(IEntity ent)
	{
		if (m_Volume && ent)
			m_Volume.OnDiscoveredEnter(ent);
	}

	override protected void OnDeactivate(IEntity ent)
	{
		if (m_Volume)
			m_Volume.OnDiscoveredExit(ent);
	}

	override protected void OnQueryFinished(bool bIsEmpty)
	{
		if (m_Volume)
		{
			m_CachedInside.Clear();
			GetEntitiesInside(m_CachedInside); // Reads the cache; does not search.
			m_Volume.ReconcileOccupants(m_CachedInside);
		}
		// Override the callback itself: the base query-finished invoker clears
		// subscribers after invocation, so a one-time subscription would be lost.
		super.OnQueryFinished(bIsEmpty);
	}
}
