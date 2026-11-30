[EntityEditorProps(category: "GameScripted/Mil Slop/Survivor", description: "Automatic Survivor fallback view following the active wall at 45 degrees downward.")]
class MS_SurvivorWallCameraClass : MS_SpectatorCameraClass {}

class MS_SurvivorWallCamera : MS_SpectatorCamera
{
	static const string CAMERA_NAME = "MS_SurvivorWallCamera";

	[Attribute("60", UIWidgets.EditBox, "Height above local terrain or water, and distance ahead of the wall on the safe side. The view looks downward at 45 degrees farther into the safe side.", "5 500 1", category: "Spectator Camera")]
	protected float m_fHeight;

	void MS_SurvivorWallCamera(IEntitySource src, IEntity parent)
	{
		SetEventMask(EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		SetName(CAMERA_NAME);
	}

	override bool GetView(out vector transform[4])
	{
		BaseWorld world = GetWorld();
		IEntity gameMode = GetGame().GetGameMode();
		if (!world || !gameMode) return false;
		RV_PlayZoneComponent zone = RV_PlayZoneComponent.Cast(gameMode.FindComponent(RV_PlayZoneComponent));
		RV_ZoneShape wall;
		if (zone) wall = zone.GetZoneShape();
		if (!wall || !wall.IsValid()) return false;
		vector focus = wall.GetCentre();
		vector inward;
		if (!wall.GetBoundaryInwardNormal(focus, inward)) return false;
		inward[1] = 0;
		if (inward.Length() < 0.001) return false;
		inward.Normalize();
		float height = Math.Max(m_fHeight, 5);
		vector position = focus + inward * height;
		focus = position + inward * height;
		float ground = Math.Max(world.GetSurfaceY(focus[0], focus[2]), world.GetSurfaceY(position[0], position[2]));
		focus[1] = Math.Max(ground, world.GetOceanBaseHeight());
		position[1] = focus[1] + height;
		SCR_Math3D.LookAt(position, focus, vector.Up, transform);
		transform[3] = position;
		return true;
	}

	override IEntity GetStreamingTarget()
	{
		vector transform[4];
		if (GetView(transform)) SetWorldTransform(transform);
		return this;
	}
}
