// The base game leaves some fired rounds unlaunched at the world origin, where they
// pile up on the server and on clients: thousands a minute with 31 armed bots.
// Rockets pass through the origin before they launch, so a round is removed only
// when a sweep finds it still parked where the previous sweep did.
class MS_ParkedRoundSweep
{
	protected const int SWEEP_MS = 5000;

	protected ref set<IEntity> m_Parked = new set<IEntity>();
	protected ref array<IEntity> m_aFound = {};

	void MS_ParkedRoundSweep()
	{
		GetGame().GetCallqueue().CallLater(Sweep, SWEEP_MS, true);
	}

	void ~MS_ParkedRoundSweep()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(Sweep);
	}

	protected void Sweep()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return;
		m_aFound.Clear();
		world.QueryEntitiesBySphere(vector.Zero, 0.1, AddParkedRound, null, EQueryEntitiesFlags.ALL);
		set<IEntity> parked = new set<IEntity>();
		foreach (IEntity round : m_aFound)
		{
			if (m_Parked.Contains(round))
				SCR_EntityHelper.DeleteEntityAndChildren(round);
			else
				parked.Insert(round);
		}
		m_Parked = parked;
	}

	protected bool AddParkedRound(IEntity entity)
	{
		if (!Projectile.Cast(entity) || entity.GetParent())
			return true;
		ProjectileMoveComponent move = ProjectileMoveComponent.Cast(entity.FindComponent(ProjectileMoveComponent));
		if (move && move.GetVelocity().LengthSq() == 0)
			m_aFound.Insert(entity);
		return true;
	}
}

modded class SCR_BaseGameMode
{
	protected ref MS_ParkedRoundSweep m_MS_ParkedRounds;

	override void EOnInit(IEntity owner)
	{
		super.EOnInit(owner);
		if (!SCR_Global.IsEditMode(owner))
			m_MS_ParkedRounds = new MS_ParkedRoundSweep();
	}
}
