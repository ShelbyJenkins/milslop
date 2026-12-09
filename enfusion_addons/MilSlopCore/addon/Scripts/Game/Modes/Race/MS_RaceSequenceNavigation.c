class MS_RaceSequenceNavigationEntityClass : MS_RaceNavigationMarkerEntityClass {}

class MS_RaceSequenceNavigationEntity : MS_RaceNavigationMarkerEntity
{
	override MS_RaceNavigationOrder CreateOrder() { return new MS_RaceSequenceNavigationOrder(); }

	MP_VehicleSequenceComponent GetSequence()
	{
		for (IEntity child = GetChildren(); child; child = child.GetSibling())
		{
			MP_VehicleSequenceComponent sequence = MP_VehicleSequenceComponent.Cast(child.FindComponent(MP_VehicleSequenceComponent));
			if (sequence) return sequence;
		}
		return null;
	}

#ifdef WORKBENCH
	override void DrawPreview()
	{
		MS_RaceTrackEntity track = GetTrack();
		if (!track) return;
		WorldEditorAPI api = _WB_GetEditorAPI();
		IEntitySource source = api.EntityToSource(this);
		if (!source || !api.IsEntityVisible(source)) return;
		int color = 0xFF55BBFF;
		Shape.CreateSphere(color, ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE | ShapeFlags.WIREFRAME, GetOrigin(), 1);
		if (track.IsCourseSelected() || api.IsEntitySelected(source))
			track.DrawPreviewLabel("AI sequence", GetOrigin(), color);
	}
#endif
}

class MS_RaceSequenceNavigationOrder : MS_RaceNavigationOrder
{
	protected MP_VehicleSequenceComponent m_Sequence;

	override protected bool Configure(MS_RaceNavigationMarkerEntity source, array<vector> points, array<float> distances, out string reason)
	{
		MS_RaceSequenceNavigationEntity marker = MS_RaceSequenceNavigationEntity.Cast(source);
		if (marker) m_Sequence = marker.GetSequence();
		if (!m_Sequence) { reason = "sequence navigation needs a child vehicle sequence"; return false; }
		return true;
	}

	override bool UsesSequence() { return true; }
	override bool ValidateVehicle(Resource vehicle, MS_RaceVehicleProfile profile, out string reason)
	{
		return m_Sequence.ValidateVehicle(vehicle, profile.m_bWheeledDrive, profile.m_Navigation != null, reason);
	}
	override MP_VehicleSequence StartSequence(IEntity vehicle)
	{
		if (!m_Sequence) return null;
		return m_Sequence.Start(vehicle);
	}
}
