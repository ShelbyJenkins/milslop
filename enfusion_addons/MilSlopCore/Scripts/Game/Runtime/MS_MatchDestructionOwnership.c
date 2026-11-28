// Native building destruction publishes spawned ruins in the destruction
// data's exclusion list. Observe only this call's additions; never sweep nearby
// world objects, or adopt into whichever match happens to be current later.
[BaseContainerProps(namingConvention: NamingConvention.NC_MUST_HAVE_NAME)]
modded class SCR_TimedPrefab
{
	override void ExecuteEffect(IEntity owner, SCR_HitInfo hitInfo, inout notnull SCR_BuildingDestructionData data)
	{
		MS_MatchEntityRegistry registry = MS_MatchEntityRegistry.FindOwner(owner);
		int before = data.m_aExcludeList.Count();
		super.ExecuteEffect(owner, hitInfo, data);
		if (!registry || !Replication.IsServer())
			return;
		for (int i = before; i < data.m_aExcludeList.Count(); i++)
		{
			IEntity ruin = data.m_aExcludeList[i];
			registry.Adopt(ruin, "destruction");
		}
	}
}
