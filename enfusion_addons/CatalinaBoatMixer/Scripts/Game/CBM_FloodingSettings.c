//! Shared defaults for a boat's flooding controller. A boat can inherit a .conf and override
//! individual fields in its inspector. Runtime code resolves these values without changing them.
[BaseContainerProps(configRoot: true)]
class CBM_FloodingSettings
{
	[Attribute("1", UIWidgets.EditBox, "Default relative capacity of each compartment. All compartments share hull health by capacity; only Hull compartments share flotation. Engine compartments reserve health without reducing the hull's flotation shares. A compartment can override this value.", category: "Compartment defaults")]
	float m_fCapacity;

	[Attribute("30", UIWidgets.EditBox, "Seconds to fill an empty compartment completely. Partial flooding finishes proportionally sooner. Minimum 0.1 seconds. A compartment can override this value.", category: "Compartment defaults")]
	float m_fFloodSeconds;

	[Attribute("60", UIWidgets.EditBox, "Seconds to drain a full compartment after its damage is repaired. Partial draining finishes proportionally sooner. Minimum 0.1 seconds. A compartment can override this value.", category: "Compartment defaults")]
	float m_fDrainSeconds;

	[Attribute("1", UIWidgets.CheckBox, "Allow seawater above a compartment's overtopping plane to enter it. The amber plane on each volume marks its opening height; individual volumes can disable this behavior.", category: "Overtopping")]
	bool m_bOvertopping;

	[Attribute("90", UIWidgets.EditBox, "Seconds to fill a compartment through overtopping at full damage and full opening exposure. Positive values only; an individual volume can override this time.", params: "0.1 inf", category: "Overtopping")]
	float m_fOvertopSeconds;

	[Attribute("1", UIWidgets.EditBox, "Water depth in metres above the overtopping plane needed for full opening exposure. Shallower immersion reduces inflow gradually. Positive values only.", params: "0.01 inf", category: "Overtopping")]
	float m_fOvertopDepth;

	[Attribute("2", UIWidgets.EditBox, "Continuous seconds with the overtopping opening dry before normal drainage can resume. Prevents individual passing waves from repeatedly starting drainage.", params: "0 inf", category: "Overtopping")]
	float m_fOvertopDryDelay;

	[Attribute("50", UIWidgets.EditBox, "Water percentage in any Engine compartment that shuts down propulsion. Hull-role compartments never trigger this rule. Individual engine rooms can override it.", params: "0 100", category: "Engine flooding")]
	float m_fEngineShutdownPercent;

	[Attribute("25", UIWidgets.EditBox, "Water percentage an Engine compartment must drain down to before it permits a deliberate restart. The engine stays stopped until restarted. Use a value below the shutdown percentage; individual engine rooms can override it.", params: "0 100", category: "Engine flooding")]
	float m_fEngineRestartPercent;

	[Attribute("0.1", UIWidgets.EditBox, "Sideways leverage of floodwater. Scales the compartment box center's local X distance from the hull center of mass. Lower values produce less list; zero removes this torque while preserving sinking force. The force stays at the center of mass height.", category: "Listing and trim")]
	float m_fListStrength;

	[Attribute("0.1", UIWidgets.EditBox, "Fore-and-aft leverage of floodwater. Scales the compartment box center's local Z distance from the hull center of mass. Lower values produce less bow or stern trim; zero removes this torque while preserving sinking force. The force stays at the center of mass height.", category: "Listing and trim")]
	float m_fTrimStrength;

	[Attribute("0", UIWidgets.EditBox, "Buoyant reserve to cancel at full flooding, in multiples of hull weight. Zero reads the boat's native Buoyancy setting. Use a positive override only when tuning a different native buoyancy setup.", category: "Buoyancy")]
	float m_fReserve;

	[Attribute("0.1", UIWidgets.EditBox, "Extra downward force at full flooding, in multiples of hull weight. Introduced gradually over the final quarter of total flooding so a submerged wreck continues to sink. Zero disables the extra force.", category: "Buoyancy")]
	float m_fSinkMargin;

	//! Native config loading applies authored values before script construction. Field
	//! initializers would erase those values; assign defaults only for an unauthored fallback.
	static CBM_FloodingSettings CreateDefaults()
	{
		CBM_FloodingSettings settings = new CBM_FloodingSettings();
		settings.m_fCapacity = 1;
		settings.m_fFloodSeconds = 30;
		settings.m_fDrainSeconds = 60;
		settings.m_bOvertopping = true;
		settings.m_fOvertopSeconds = 90;
		settings.m_fOvertopDepth = 1;
		settings.m_fOvertopDryDelay = 2;
		settings.m_fEngineShutdownPercent = 50;
		settings.m_fEngineRestartPercent = 25;
		settings.m_fListStrength = 0.1;
		settings.m_fTrimStrength = 0.1;
		settings.m_fReserve = 0;
		settings.m_fSinkMargin = 0.1;
		return settings;
	}
}
