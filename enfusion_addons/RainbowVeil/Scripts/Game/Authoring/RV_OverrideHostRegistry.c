// Per-match settings overrides are ordinary entities that carry RainbowVeil
// settings components: the host that selects a zone hands RainbowVeil the
// entity and a stable key. The authority applies the entity directly; proxies
// receive only the replicated key and resolve it back to the same world entity
// through a resolver the consuming mode registers. RainbowVeil never scans the
// world for overrides and never learns what the key means.

class RV_OverrideHostResolver
{
	// The world entity carrying the override for this zone and key, or null
	// when this resolver does not know the key.
	IEntity Resolve(BaseWorld world, string zoneId, string overrideKey)
	{
		return null;
	}
}

class RV_OverrideHostRegistry
{
	protected static ref array<ref RV_OverrideHostResolver> s_aResolvers = {};

	// Idempotent per resolver instance; callers keep their own once-guard so a
	// resolver type is not registered once per authored entity.
	static void Register(RV_OverrideHostResolver resolver)
	{
		if (resolver && s_aResolvers.Find(resolver) == -1)
			s_aResolvers.Insert(resolver);
	}

	static IEntity Resolve(BaseWorld world, string zoneId, string overrideKey)
	{
		if (overrideKey.IsEmpty())
			return null;
		foreach (RV_OverrideHostResolver resolver : s_aResolvers)
		{
			if (!resolver)
				continue;
			IEntity host = resolver.Resolve(world, zoneId, overrideKey);
			if (host && !host.IsDeleted())
				return host;
		}
		return null;
	}
}
