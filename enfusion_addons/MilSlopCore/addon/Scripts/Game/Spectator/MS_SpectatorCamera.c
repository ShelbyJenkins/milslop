[EntityEditorProps(category: "GameScripted/Mil Slop/Cameras", description: "Fixed spectator view. Place and rotate in the world; give it a unique entity name.")]
class MS_SpectatorCameraClass : GenericEntityClass
{
}

class MS_SpectatorCamera : GenericEntity
{
	[Attribute("60", UIWidgets.Slider, "Vertical field of view in degrees.", "10 120 1", category: "Spectator Camera")]
	protected float m_fVerticalFov;

	float GetVerticalFov() { return m_fVerticalFov; }

	bool GetView(out vector transform[4])
	{
		GetWorldTransform(transform);
		return true;
	}

	IEntity GetStreamingTarget() { return this; }
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Cameras", description: "Spectator view following a named vehicle. Offset is in the vehicle's local coordinates.")]
class MS_VehicleSpectatorCameraClass : MS_SpectatorCameraClass
{
}

class MS_VehicleSpectatorCamera : MS_SpectatorCamera
{
	protected RplId m_TargetId = RplId.Invalid();

	void SetTargetId(RplId targetId) { m_TargetId = targetId; }

	[Attribute("", UIWidgets.EditBox, "Unique world entity name of the vehicle to follow.", category: "Spectator Camera")]
	protected string m_sVehicleName;

	[Attribute("0 3 -8", UIWidgets.EditBox, "Camera offset relative to the vehicle: right, up, forward.", category: "Spectator Camera")]
	protected vector m_vOffset;

	[Attribute("0", UIWidgets.EditBox, "Distance from the vehicle origin in metres. Zero uses the position offset unchanged; a positive value scales that offset to this distance.", "0 inf", category: "Spectator Camera")]
	protected float m_fFollowDistance;

	[Attribute("0 0 0", UIWidgets.EditBox, "Camera-local yaw, pitch and roll in degrees, applied after aiming at the look-at point. Zero keeps aiming at that point.", category: "Spectator Camera")]
	protected vector m_vAngleOffset;

	[Attribute("0 1 0", UIWidgets.EditBox, "Point to look at relative to the vehicle origin.", category: "Spectator Camera")]
	protected vector m_vLookAtOffset;

	override IEntity GetStreamingTarget()
	{
		if (m_TargetId.IsValid())
		{
			RplComponent replication = RplComponent.Cast(Replication.FindItem(m_TargetId));
			if (replication)
				return replication.GetEntity();
			return null;
		}
		if (m_sVehicleName.IsEmpty())
			return null;
		return GetWorld().FindEntityByName(m_sVehicleName);
	}

	override bool GetView(out vector transform[4])
	{
		IEntity target = GetStreamingTarget();
		if (!target)
			return false;
		vector offset = m_vOffset;
		if (m_fFollowDistance > 0)
		{
			if (offset.Length() < 0.01)
				return false;
			offset = offset.Normalized() * m_fFollowDistance;
		}
		vector position = target.CoordToParent(offset);
		vector focus = target.CoordToParent(m_vLookAtOffset);
		if (vector.Distance(position, focus) < 0.01)
			return false;
		SCR_Math3D.LookAt(position, focus, vector.Up, transform);
		vector rotation[3];
		Math3D.AnglesToMatrix(m_vAngleOffset, rotation);
		Math3D.MatrixMultiply3(transform, rotation, transform);
		transform[3] = position;
		return true;
	}
}
