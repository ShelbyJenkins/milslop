[ComponentEditorProps(category: "GameScripted/Nobody's Sea", description: "Clients draw this floating prop's height smoothly between its replicated 2 cm steps")]
class NS_ProxyHeightSmoothingComponentClass : ScriptComponentClass {}

// Vehicles with scripted buoyancy are smoothed without this component.
class NS_ProxyHeightSmoothingComponent : ScriptComponent
{
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!Replication.IsClient())
			return;
		// OnPostInit runs even when the component is switched off.
		bool enabled = true;
		BaseContainer source = GetComponentSource(owner);
		if (source)
			source.Get("Enabled", enabled);
		if (enabled)
			NS_ProxyHeightSmoother.Register(owner);
	}
}
