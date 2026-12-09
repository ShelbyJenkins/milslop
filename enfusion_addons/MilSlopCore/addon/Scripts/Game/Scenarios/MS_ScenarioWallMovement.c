// scenario supplies the start event; RainbowVeil owns the delay and traversal.
class MS_ScenarioWallMovement
{
	static bool Trigger(IEntity host, out string failure)
	{
		failure = "";
		RV_VeilMotionComponent motion = RV_VeilMotionComponent.Cast(host.FindComponent(RV_VeilMotionComponent));
		if (!motion)
			failure = "wall_movement_driver_missing";
		else if (!motion.TriggerStraightWallMovement())
			failure = "wall_movement_trigger_rejected";
		return failure.IsEmpty();
	}
}
