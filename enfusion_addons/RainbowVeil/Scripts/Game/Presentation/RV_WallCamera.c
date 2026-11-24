// Camera clipping stays independent of body physics and optional zone effects.
class RV_WallCamera
{
	static vector Constrain(vector position, RV_ZoneShape shape, float outerBounds)
	{
		vector inward;
		if (!shape || !shape.GetBoundaryInwardNormal(position, inward)) return position;
		float clearance = RV_OuterCurtainSettings.ResolveThickness(shape) * 0.5 + 0.3;
		float gap = outerBounds - shape.SignedDistance(position);
		return position + inward * Math.Max(0, clearance - gap);
	}
}

modded class SCR_CharacterCameraHandlerComponent
{
	override void OnAfterCameraUpdate(float pDt, bool pIsKeyframe, inout vector transformMS[4], inout vector transformWS[4])
	{
		super.OnAfterCameraUpdate(pDt, pIsKeyframe, transformMS, transformWS);
		if (!Is3rdPersonView()) return;
		PlayerController player = GetGame().GetPlayerController();
		if (!player || player.GetControlledEntity() != GetOwner()) return;
		IEntity gameMode = GetGame().GetGameMode();
		RV_ZoneConfigurationComponent settings = RV_BoundaryRuntime.ResolveConfiguration(gameMode);
		if (!settings || !settings.GetCurtainEnabled() || !settings.GetOuterCurtainEnabled()
			|| !settings.GetOuterCurtainSettings().m_bSoftContactEnabled) return;
		RV_BoundaryQuery query;
		if (!RV_BoundaryRuntime.AcquireBoundaryQuery(gameMode, query)) return;
		vector constrained = RV_WallCamera.Constrain(transformWS[3], query.GetShape(), query.GetOuterBounds());
		vector delta = constrained - transformWS[3];
		// The camera may be relative to a vehicle attachment instead of the
		// character. Its two orientations give the correct basis for either.
		transformMS[3] = transformMS[3] + delta.InvMultiply3(transformWS).Multiply3(transformMS);
		transformWS[3] = constrained;
		if (delta.LengthSq() > 0) UpdateHeadVisibility(constrained);
	}
}
