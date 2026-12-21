// Spawn the same collider outside World Editor's entity inventory.
class DTF_QueryFixture : EWC_WorldRead
{
	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_WorldEditResponse resp = new EWC_WorldEditResponse();
		WorldEditorAPI api = ReadApi(resp);
		if (!api)
			return resp;
		IEntitySource barrel = api.FindEntityByName("DTF_QueryBarrel");
		Resource resource = Resource.Load(barrel.GetAncestor().GetResourceName());
		EntitySpawnParams spawn = new EntitySpawnParams();
		spawn.Transform[3] = "100 16 96";
		IEntity loose = GetGame().SpawnEntityPrefab(resource, api.GetWorld(), spawn);
		if (!loose || api.EntityToSource(loose))
		{
			resp.Refuse("fixture-failed", "Expected a runtime barrel without an editor source");
			return resp;
		}
		resp.status = "ok";
		return resp;
	}
}
