// Keep standalone test fixtures aligned with the world's saved material selection.
[EntityEditorProps(category: "GameScripted/Nobody's Sea/Testing")]
class NS_OceanTestWorldClass : GenericWorldEntityClass {}
class NS_OceanTestWorld : GenericWorldEntity
{
	void NS_OceanTestWorld(IEntitySource src, IEntity parent)
	{
#ifndef WORKBENCH
		ResourceName simulation, surface;
		bool known = src && src.Get("OceanSimulation",simulation) && src.Get("OceanMaterial",surface);
		NS_OceanMaterialBinding.SetWorldSource(GetWorld(),simulation,surface,known);
#endif
	}
}
