//! Optional live check of the actual flooding-test prefab's registered actions. Run only on
//! a fresh Adelaide, on the server, when the check runner explicitly requests manual controls.
//! This exercises native action registration and methods; a player still checks menu visibility
//! and the interaction request crossing the network.
class CBMC_FloodingControls
{
	static bool Run(IEntity boat)
	{
		if (!boat || Replication.IsClient())
			return Result(false, "requires_server_boat");

		ActionsManagerComponent manager = ActionsManagerComponent.Cast(boat.FindComponent(ActionsManagerComponent));
		CBM_FloodingComponent flooding = CBM_FloodingComponent.Cast(boat.FindComponent(CBM_FloodingComponent));
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(boat.FindComponent(SCR_DamageManagerComponent));
		if (!manager || !manager.IsEnabled() || !flooding || !flooding.IsReady() || !damage)
			return Result(false, "missing_ready_components");
		HitZone hull = damage.GetDefaultHitZone();
		if (!hull || Math.AbsFloat(hull.GetHealth() - hull.GetMaxHealth()) > 0.01 || flooding.GetTotalFlooding() > 0.001)
			return Result(false, "requires_fresh_adelaide");
		float damagedHealth = hull.GetMaxHealth() - 40625;
		if (!manager.GetContext("helm_door") || !manager.GetContext("helm_seat"))
			return Result(false, "missing_helm_contexts");

		array<BaseUserAction> actions = {};
		manager.GetActionsList(actions);
		int damageCount;
		int repairCount;
		int reportCount;
		CBM_FloodDamageUserAction selectedDamage;
		CBM_FloodDamageUserAction starboardDamage;
		CBM_FloodRepairUserAction repair;
		foreach (BaseUserAction action : actions)
		{
			CBM_FloodingTestAction testAction = CBM_FloodingTestAction.Cast(action);
			if (!testAction)
				continue;
			string name = action.GetActionName();
			if (action.GetOwner() != boat || !action.GetUIInfo() || name.IsEmpty() || action.GetContextIndex("helm_door") < 0 || action.GetContextIndex("helm_seat") < 0 || action.HasLocalEffectOnly() || action.CanBroadcast() || !testAction.CanBeShownScript(null))
				return Result(false, "invalid_action_registration name=" + name);
			CBM_FloodDamageUserAction damageAction = CBM_FloodDamageUserAction.Cast(action);
			if (damageAction)
			{
				damageCount++;
				if (name.Contains("Fore port") && name.Contains("40625"))
					selectedDamage = damageAction;
				if (name.Contains("Fore starboard") && name.Contains("40625"))
					starboardDamage = damageAction;
			}
			if (CBM_FloodRepairUserAction.Cast(action))
			{
				repairCount++;
				repair = CBM_FloodRepairUserAction.Cast(action);
			}
			if (CBM_FloodStatusUserAction.Cast(action))
				reportCount++;
		}
		if (damageCount != 8 || repairCount != 1 || reportCount != 1 || !selectedDamage || !starboardDamage || !repair)
			return Result(false, string.Format("action_counts damage=%1 repair=%2 report=%3", damageCount, repairCount, reportCount));
		if (!selectedDamage.CanBePerformedScript(null) || repair.CanBePerformedScript(null))
			return Result(false, "incorrect_pristine_action_availability");

		string before = selectedDamage.GetActionName();
		selectedDamage.PerformAction(boat, null);
		string after = selectedDamage.GetActionName();
		bool applied = Math.AbsFloat(hull.GetHealth() - damagedHealth) < 0.01 && Math.AbsFloat(flooding.GetDamage(0) - 0.25) < 0.001;
		for (int i = 1; i < flooding.GetCompartmentCount(); i++)
			applied = applied && flooding.GetDamage(i) < 0.001;
		bool renamed = before != after && after.Contains("damage 25 pct");
		bool repairAvailable = repair.CanBePerformedScript(null);
		Print(string.Format("CBM_FLOOD_CONTROLS event=damage applied=%1 renamed=%2 repair_available=%3 health=%4 before=%5 after=%6", applied, renamed, repairAvailable, hull.GetHealth(), before, after), LogLevel.NORMAL);

		// Always repair after the stimulus, including a failed assertion, so this optional check
		// leaves the ordinary flooding schedule a fresh hull. Target reconciliation may occur on
		// the next fixed frame; the runner's following baseline observes that recovery.
		repair.PerformAction(boat, null);
		bool repaired = Math.AbsFloat(hull.GetHealth() - hull.GetMaxHealth()) < 0.01;
		// No frame passes between repair and a hit to a different region. The pre-damage health
		// reconciliation must clear the old target before routing this new hit.
		starboardDamage.PerformAction(boat, null);
		bool repairThenHit = Math.AbsFloat(hull.GetHealth() - damagedHealth) < 0.01 && flooding.GetDamage(0) < 0.001 && Math.AbsFloat(flooding.GetDamage(1) - 0.25) < 0.001;
		for (int checkIndex = 2; checkIndex < flooding.GetCompartmentCount(); checkIndex++)
			repairThenHit = repairThenHit && flooding.GetDamage(checkIndex) < 0.001;
		Print(string.Format("CBM_FLOOD_CONTROLS event=repair_hit same_frame=1 pass=%1 health=%2 port=%3 starboard=%4", repairThenHit, hull.GetHealth(), flooding.GetDamage(0), flooding.GetDamage(1)), LogLevel.NORMAL);
		repair.PerformAction(boat, null);
		repaired = repaired && Math.AbsFloat(hull.GetHealth() - hull.GetMaxHealth()) < 0.01;
		return Result(applied && renamed && repairAvailable && repaired && repairThenHit, string.Format("damage_actions=%1 repair_actions=%2 report_actions=%3 repaired=%4 health=%5 target_after_repair=%6", damageCount, repairCount, reportCount, repaired, hull.GetHealth(), flooding.GetDamage(1)));
	}

	protected static bool Result(bool passed, string detail)
	{
		Print(string.Format("CBM_FLOOD_CONTROLS event=complete pass=%1 detail=%2", passed, detail), LogLevel.NORMAL);
		return passed;
	}
}
