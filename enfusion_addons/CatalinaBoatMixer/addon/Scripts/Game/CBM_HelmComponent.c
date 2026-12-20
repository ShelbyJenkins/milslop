[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "The boat's scripted helm, handling, captain's seat access, and large-ship crash behavior.")]
class CBM_HelmComponentClass : ScriptComponentClass
{
}

//! Script access to a boat's helm, and its handling setting.
//!
//! A script takes the helm with StartEngine, SetThrottle or SetRudder and keeps it until
//! ReleaseHelm, or a player takes the helm. While it holds the helm and nobody sits
//! in the captain's seat, its orders reach
//! the vehicle simulation every physics step on the server, and the boat's replicated movement
//! carries the result to clients; a seated captain keeps the helm. Calls on a client change
//! nothing. The orders drive the same simulation a captain does, so the boat moves exactly as one
//! driven from the captain's seat. A boat at rest out of the water sleeps and its physics steps
//! stop, so an order of power or rudder wakes it, as the vehicle controller wakes a vehicle for
//! its captain's throttle or wheel.
//!
//! Above handling setting 1 the helm adds assisted thrust, drag and turn wherever the boat is
//! simulated, as vanilla vehicle forces do, so a captain and a script see the same handling.
//!
//! A boat whose slots hold CBM_OutboardComponent entities is pushed at them instead of at native
//! thrust points, wherever the boat is simulated: the thrust its buoyancy component authors,
//! shared evenly between them, by a propeller's law. With the engine running, any throttle turns
//! the propeller with the engine, at the share of its full speed that the engine's revs are of the
//! revs it turns at full throttle, and the push is the square of that share, as a propeller's
//! thrust goes with the square of its speed. With no throttle a brake over 0.04 gives full astern;
//! a reverse gear swaps ahead and astern.
//!
//! The boat's dashboard lights, the light manager's Dashboard type, are on while its engine runs.
//! The authority switches them, and the light manager carries the state to every machine, so a
//! dash switch or gauge authored as a Dashboard surface glows with the engine. The light manager
//! keeps a type's state only for a boat with a light slot of that type. The engine's own start and
//! stop events switch them, so they follow the engine of a boat asleep on land too, whose physics
//! steps have stopped.
//!
//! The push's signed share of full push, from -1 full astern to 1 full ahead, is what a
//! CBM_PropellerComponent spins its propeller by, at the speed that gives that push. The machine
//! that owns the boat computes it and the server replicates it, so every machine reads the same
//! share from GetPushShare. The propeller's spin-up and spin-down times and its judder at full
//! spin are the boat's, set here under Propeller, so each boat prefab tunes its own.
//!
//! An order that reverses the push waits for the propeller to stop. The helm closes its own spin
//! on the propeller's speed by the propeller part's rule, and while that spin turns against the
//! order the push is nothing, so the propeller runs down to rest at its spin-down time and only
//! then pushes the other way. A dedicated server, which spins no part, waits the same.
//!
//! A boat has no brakes: CBM_Boat_Base.et gives its wheels no brake torque, no axle a handbrake and
//! its HUD no handbrake indicator, and its captain sees no handbrake control hints. The brake key
//! still reaches the helm as the vehicle's brake input, which the push reads as full astern, for a
//! crash stop, and from a stop the gearbox goes astern in reverse. The vehicle controller holds a
//! stopped vehicle's brake only while one of its wheels touches the ground, and CBM_Boat_Base.et
//! casts the wheels' ground ray for no layer, so a boat's brake input is only ever the key. It also
//! gives the vehicle controller a flat ReverseCurve: the base curve closes the throttle as the revs
//! rise in reverse while the turbo key is up, which would hold the push astern at six tenths.
//!
//! A brake order opens the engine's throttle, so the engine revs while it pushes full astern. The
//! vehicle controller keeps the gear ahead and the throttle closed under the reverse key until the
//! boat has all but stopped, which would leave the engine at idle through a whole crash stop. The
//! helm writes the brake input into the simulation's throttle every physics step of the order and
//! closes it as the order ends. The controller closes the throttle again each time it updates, so
//! the engine gets a share of it and settles below its top revs; the push is full astern whatever
//! the revs, as the native thrust's law gives it.
//!
//! As the engine stops the helm puts the gearbox in neutral. The wheels touch nothing and have no
//! brakes, so once they have spun they keep spinning, and in gear they would hold a stopped
//! engine's revs up for minutes; in neutral the revs fall to nothing at once. The vehicle
//! controller engages a gear again when the engine is next run.
//!
//! Where it simulates the boat the helm measures the boat's response every physics step: the drag
//! along the hull, from the thrust it applied less the acceleration the hull got, the radius full
//! rudder turns the boat on at each push, and how fast the engine's revs climb at full throttle. Its
//! top speed and stopping distance follow from the drag, the climb and the thrust left by the
//! engine's damage, so all of them change with damage and flooding as they come.
class CBM_HelmComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Players may take the captain's seat and drive the boat. Off hides and blocks the captain's get-in action and stops AI from piloting the boat, for a boat that is a prop or that only scripts steer.")]
	protected bool m_bPlayerHelm;

	[Attribute("0", UIWidgets.CheckBox, "Disable fuel consumption, tank leaks and fuel transfer, and hide the pilot's fuel gauge. Engine damage and drowning still apply.", category: "Fuel"), RplProp(onRplName: "ApplyFuelMode")]
	protected bool m_bInfiniteFuel;

	[Attribute("0", UIWidgets.CheckBox, "Treat this boat and its parts as moving walls for vehicle crash damage. Uses the contacting vehicle's mass and closing speed into the surface, with the same rule on decks, in docks and outside. Off uses stock vehicle collision damage.", category: "Collision Damage")]
	protected bool m_bSurfaceRelativeCrashDamage;

	[Attribute("1", UIWidgets.Slider, "Handling from realistic to assisted. 1 is the handling the native buoyancy tune gives, 3 the assisted handling the Assisted values give, or Assisted Seconds To Speed and Assisted Turn Scale where those are 0; settings between blend the two.", params: "1 3 0.1")]
	protected float m_fHandling;

	[Attribute("0", UIWidgets.EditBox, "Assisted handling: acceleration at full ahead, m/s2. It replaces the native thrust's at setting 3. 0 keeps the native thrust, or Assisted Seconds To Speed scales it.")]
	protected float m_fAssistedAhead;

	[Attribute("0", UIWidgets.EditBox, "Assisted handling: acceleration at full astern, m/s2. 0 keeps the native thrust, or Assisted Seconds To Speed scales it.")]
	protected float m_fAssistedAstern;

	[Attribute("0", UIWidgets.EditBox, "Assisted handling: hull drag per metre; the deceleration in m/s2 is this times the speed squared. It replaces the native drag along the hull at setting 3. 0 keeps the native drag, or Assisted Seconds To Speed scales it.")]
	protected float m_fAssistedQuadraticDrag;

	[Attribute("0", UIWidgets.EditBox, "Assisted handling: hull drag per second; the deceleration in m/s2 is this times the speed. It replaces Measured Linear Drag at setting 3. 0 keeps that, or Assisted Seconds To Speed scales it.")]
	protected float m_fAssistedLinearDrag;

	[Attribute("0", UIWidgets.EditBox, "Assisted handling: yaw acceleration added at full rudder, in rad/s2 per m/s of speed ahead, which tightens the native turning circle. 0 takes it from Assisted Turn Scale.")]
	protected float m_fAssistedTurn;

	[Attribute("0", UIWidgets.EditBox, "Assisted handling where the Assisted thrust and drag values are 0: seconds from rest to 90% of top speed at setting 3. The native thrust ahead and astern and the measured drag along the hull are all scaled by the factor that gets there, so the top speed stays the native one and the boat stops as many times sooner. The native push follows the propeller's spin-up, which adds to the time. Needs Measured Quadratic Drag. 0 keeps the native thrust and drag.", params: "0 600 0.1")]
	protected float m_fAssistedSecondsToSpeed;

	[Attribute("1", UIWidgets.EditBox, "Assisted handling where Assisted Turn is 0: how many times tighter than the native turning circle the boat turns ahead at setting 3. Its yaw is brought up to its speed over a turning radius of Measured Turn Radius divided by this, in proportion to the rudder. Needs Measured Turn Radius. 1 keeps the native turn.", params: "1 10 0.1")]
	protected float m_fAssistedTurnScale;

	[Attribute("0", UIWidgets.EditBox, "Native drag along the hull per metre, measured in the boat's calm driving trials. Deceleration in m/s2 is this times the speed squared. 0 uses the estimate from HydrodynamicScaleLinear z, which fits the HMAS Adelaide.", params: "0 inf 0.0001", precision: 5)]
	protected float m_fMeasuredQuadraticDrag;

	[Attribute("0", UIWidgets.EditBox, "Native drag along the hull per second, measured in the boat's calm driving trials. Deceleration in m/s2 is this times the speed.", params: "0 inf 0.0001", precision: 5)]
	protected float m_fMeasuredLinearDrag;

	[Attribute("0", UIWidgets.EditBox, "Native turning radius at full ahead and full rudder, in metres, measured in the driving trials' turn.", params: "0 inf 0.01")]
	protected float m_fMeasuredTurnRadius;

	[Attribute(uiwidget: UIWidgets.CurveDialog, desc: "Boat-supplied native full-steering turning radius. X is speed in km/h; Y is radius in metres. Assisted handling adjusts this response. Instances inherit their vessel's curve; pivoting is separate.", params: "type=Linear, ends=OpenFlat, paramRange=0 100, valueRange=0 10000", category: "Navigation")]
	protected ref CurveFloat m_TurnRadiusBySpeed;

	[Attribute("0", UIWidgets.EditBox, "Hull drag per metre added while the boat moves astern, at every handling setting; the deceleration in m/s2 is this times the speed astern squared. A square transom ploughs where a bow parts the water, and the native drag along the hull is the same both ways, so this lets a boat push hard astern and still top out at a low speed.", params: "0 10 0.0001", precision: 4)]
	protected float m_fAsternDrag;

	[Attribute("0", UIWidgets.Slider, "Share of the hull's yaw damping taken off while the boat moves astern. A boat backing pivots near its stern and its bow swings wide, where the native yaw damping, HydrodynamicScaleAngular y, resists a turn the same both ways.", params: "0 0.95 0.01")]
	protected float m_fAsternYawRelief;

	[Attribute("0", UIWidgets.Slider, "Share of the hull's yaw damping taken off at rest. A hull resists a turn by the water passing it, where the native yaw damping, HydrodynamicScaleAngular y, resists a turn the same at any speed: the hull keeps the share of it that its speed through the water, counting the speed its ends turn at, is of the native tune's top speed, and never less than this leaves. A slow boat turns tighter under the same push, and the turn at top speed stays the native one. Set Drift Resistance with it, or a hull eased of its yaw damping slides wide of its heading in a turn.", params: "0 0.95 0.01")]
	protected float m_fRestYawRelief;

	[Attribute("0", UIWidgets.EditBox, "Drift resistance: the hull's sideways deceleration while it moves along its length at a drift angle, as a keel pushes back, in m/s2 per m/s of sideways speed and per m/s of speed along the hull. The native drag across the hull grows with the sideways speed alone, so a hull moving ahead slides wide of its heading in a turn.", params: "0 10 0.001", precision: 3)]
	protected float m_fDriftResistance;

	[Attribute("30", UIWidgets.Slider, "How far the outboards' push turns to either side at full helm, in degrees.", params: "0 90 1")]
	protected float m_fLockAngle;

	[Attribute("0", UIWidgets.EditBox, "Coasting rudder: the boat's sideways acceleration at each outboard at full helm with the push stopped, in m/s2 per (m/s)2 of speed along the hull, so the boat answers the helm with the throttle closed. It eases off as the push rises and is gone at full push, which leaves the full-throttle turn as the push alone gives it. A pod's own rudder adds to it at any push.", params: "0 1 0.0001", precision: 4)]
	protected float m_fCoastingRudder;

	[Attribute("2", UIWidgets.EditBox, "Seconds the propeller part takes to spin up from rest to full spin, the fastest turn a frame can show.", params: "0.01 30 0.01", category: "Propeller")]
	protected float m_fPropellerSpinUpSeconds;

	[Attribute("3", UIWidgets.EditBox, "Seconds the propeller part takes to spin down from full spin to rest.", params: "0.01 30 0.01", category: "Propeller")]
	protected float m_fPropellerSpinDownSeconds;

	[Attribute("1", UIWidgets.Slider, "How far the propeller part may jump each frame at full spin, as a share of the angle between two blades: 0 holds it still, 1 shows any blade position, as a fast propeller looks with no motion blur.", params: "0 1 0.05", category: "Propeller")]
	protected float m_fPropellerJudder;

	//! Native buoyancy acceleration per unit of ThurstForward or ThurstReverse, and native drag per
	//! metre per unit of HydrodynamicScaleLinear z, both independent of mass. A boat's rigid body
	//! carries no linear damping.
	static const float NATIVE_THRUST_ACCELERATION = 1.0;
	static const float NATIVE_QUADRATIC_DRAG = 0.00663;
	//! Throttle or brake the native thrust takes as an order.
	static const float NATIVE_ORDER_THRESHOLD = 0.04;
	//! Throttle at which the engine counts as at full throttle, the change of its revs a second
	//! within which they count as settled there, and the seconds they must stay settled. An engine
	//! climbing in reverse holds its revs at its redline for about a tenth of a second.
	static const float FULL_THROTTLE = 0.99;
	static const float SETTLED_REVS_RATE = 50;
	static const float SETTLED_SECONDS = 0.25;
	//! Change of the push share that is sent on to the other machines.
	static const float PUSH_SHARE_STEP = 0.02;
	//! Seconds between two sends of the push share, at most ten a second.
	static const float PUSH_SHARE_INTERVAL = 0.1;
	//! Sternway, m/s, at which the astern yaw relief is whole.
	static const float ASTERN_RELIEF_SPEED = 1;
	//! Seconds Assisted Turn Scale takes to ease the yaw it holds from rest up to its turn.
	static const float TURN_IN_SECONDS = 1;
	//! Seconds the boat carries a character put on it whom the deck link has not taken.
	static const float BOARDING_SECONDS = 1;
	//! Seconds the deck link must have held a character before a player may take them over.
	static const float BOARDING_SETTLE_SECONDS = 0.25;
	//! Seconds the boat remembers where it put a spawned character, for the handover: the game's
	//! spawn preload can hold a handover back for ten seconds.
	static const float BOARDING_PLACE_SECONDS = 12;
	//! Seconds the boat carries a character the server has given over to a player.
	static const float HANDOVER_SECONDS = 0.5;
	//! How far a character given over may stand from their place before the boat puts them back, metres.
	static const float HANDOVER_SLACK = 0.25;
	//! How far above and below a character put on the boat its deck is looked for, metres.
	static const float BOARDING_DECK_ABOVE = 0.25;
	static const float BOARDING_DECK_BELOW = 0.5;
	//! How far above the collider under them a standing character's origin rides, metres.
	static const float BOARDING_DECK_CLEARANCE = 0.05;
	//! How far below a character a boat counts as under them: the height of a vehicle standing on its deck.
	static const float UNDER_FEET_METRES = 4;
	//! How far from a door's place the boat looks for clear deck for someone leaving a seat, and how
	//! far apart the places it tries lie, metres.
	static const float EXIT_REACH = 2.4;
	static const float EXIT_STEP = 0.2;
	//! How far above and below a place its deck is looked for, metres.
	static const float EXIT_DECK_ABOVE = 1;
	static const float EXIT_DECK_BELOW = 0.6;
	//! How far a place's deck may lie above or below the deck at the door, metres. A bench top lies
	//! farther above it.
	static const float EXIT_DECK_STEP = 0.35;
	//! Seconds a door stays aimed at clear deck. The engine puts the character down within a few
	//! frames of their leaving the seat.
	static const float EXIT_AIM_SECONDS = 2;
	//! Half the width of the room a standing character takes, metres: a character collides as a
	//! capsule 0.75 m across. The room is tried at three heights above the deck, the lowest for
	//! what stands a hand's breadth off it, as the foot of a seat.
	static const float STANDING_RADIUS = 0.4;
	static const float STANDING_ROOM_LOW = 0.5;
	static const float STANDING_ROOM_MIDDLE = 0.95;
	static const float STANDING_ROOM_HIGH = 1.4;
	//! How near another character a place may lie, standing or seated, metres between their
	//! middles: with room to spare, the width of a capsule and a little over, and with none, the
	//! width of a capsule. A character in a seat, and the seat the character is leaving, count
	//! while they lie less than STANDING_DECKS_APART above or below the place, on the same deck.
	static const float STANDING_APART = 0.9;
	static const float STANDING_TIGHT = 0.78;
	static const float STANDING_DECKS_APART = 1.6;
	//! The engine puts a character the server controls down up to this many physics steps of the
	//! boat's travel behind the place it reads. The place must be clear every half step that far.
	static const float EXIT_TRAIL_STEPS = 1.5;
	//! Seconds over which the measured drag and turn forget what they saw.
	static const float RESPONSE_SECONDS = 20;
	//! Seconds of the tune's drag, at the tune's top speed, that steady the measured drag.
	static const float TUNE_DRAG_SECONDS = 2;
	//! Speed along the hull below which drag is not measured, m/s; there the sea's push swamps it.
	static const float DRAG_MIN_SPEED = 1;
	//! Rudder and headway, m/s, below which the turn is not measured, and the rudder-squared seconds of
	//! it that make a measure. A push astern is never measured.
	static const float TURN_MIN_RUDDER = 0.1;
	static const float TURN_MIN_SPEED = 1;
	static const float TURN_MIN_WEIGHT = 0.5;
	//! Spread of the push shares measured in turns, as a standard deviation from 0 to 1, below which
	//! the push's effect on the turn is not told apart.
	static const float TURN_PUSH_SPREAD = 0.15;
	//! The widest turning radius told, metres, given where the fit finds no turn at a push.
	static const float TURN_MAX_RADIUS = 10000;
	//! Speed along the hull below which a boat counts as stopped, m/s.
	static const float STOP_SPEED = 0.5;
	//! The shortest step the stopping distance takes while the push astern builds, seconds, and the
	//! most steps it takes there.
	static const float STOP_STEP_SECONDS = 0.1;
	static const int STOP_STEPS = 50;

	//! Ordered power from -1, full astern, to 1, full ahead.
	protected float m_fThrottle;
	//! Ordered rudder from -1, hard to port, to 1, hard to starboard.
	protected float m_fRudder;
	protected bool m_bScripted;

	protected VehicleWheeledSimulation m_Simulation;
	protected CBM_BoatRouteDriver m_Navigation;
	protected CarControllerComponent m_Controller;
	protected BuoyancyComponent m_Buoyancy;
	protected RplComponent m_Rpl;
	protected SCR_VehicleDamageManagerComponent m_Damage;
	protected BaseLightManagerComponent m_Lights;
	//! What setting 3 adds to the native tune: acceleration at full ahead and full astern, and drag.
	protected float m_fAddedAhead;
	protected float m_fAddedAstern;
	protected float m_fAddedQuadraticDrag;
	protected float m_fAddedLinearDrag;
	//! Whether setting 3 turns the boat over Measured Turn Radius scaled by Assisted Turn Scale.
	protected bool m_bScaledTurn;
	//! Yaw rate the scaled turn holds the boat to, rad/s, eased toward its turn over TURN_IN_SECONDS.
	protected float m_fScaledYawRate;
	//! The native tune's acceleration at full ahead and full astern, m/s2, which outboards push.
	protected float m_fNativeAhead;
	protected float m_fNativeAstern;
	protected int m_iNativeThrustPoints;
	//! The native tune's yaw damping, per second.
	protected float m_fNativeYawDamping;
	protected float m_fPreviewSideDrag;
	protected float m_fPreviewRevsUp;
	protected float m_fPreviewRevsDown;
	protected float m_fPreviewIdleRevs;
	protected float m_fPreviewMaxRevs;
	bool m_bPredictingRoute;
	//! The native tune's top speed, m/s: where its thrust ahead meets its drag along the hull.
	protected float m_fNativeTopSpeed;
	//! Half the hull's length, metres, from its bounds.
	protected float m_fHalfLength;
	protected ref array<CBM_OutboardComponent> m_aOutboards;
	//! The push's share this machine computed in its last physics step, where it simulates the boat.
	protected float m_fPushShare;
	//! The propeller's spin as the push sees it, closed on the propeller's speed by the propeller
	//! part's own rule, so a reversed order waits for it to run down to rest.
	protected float m_fPushSpin;
	//! The push an overpowered engine adds by turning past its full revs, as a share of its push at
	//! full revs.
	protected float m_fOverRevPush = 1;
	//! The revs the engine last settled at under full throttle, at which the propeller turns at full
	//! speed; the engine's top revs until it has.
	protected float m_fFullRevs;
	//! Seconds the engine's revs have stayed settled at full throttle.
	protected float m_fSettledSeconds;
	//! The engine's revs and the simulation's throttle in the last physics step that pushed the
	//! outboards.
	protected float m_fLastRevs;
	protected float m_fLastThrottle;
	//! Running sums, each decaying over RESPONSE_SECONDS, of the revs the engine climbed in gear at full
	//! throttle below its peak-power revs, and of the seconds it took to climb them.
	protected float m_fClimbRevs;
	protected float m_fClimbSeconds;
	//! Whether the last physics step opened the throttle for a brake order.
	protected bool m_bBrakeThrottle;
	//! Whether a player at the helm holds the throttle with Helm Hold. The native
	//! controller's brake then only stands for the held position astern, never a brake order.
	protected bool m_bHeldThrottle;
	//! Seconds since the share was last sent on to the other machines.
	protected float m_fSinceSentPushShare;
	//! The owner's share as the server replicates it, to every machine, the owner's included.
	[RplProp()]
	protected float m_fReplicatedPushShare;
	//! The characters the boat carries to its deck link, on the server.
	protected ref array<ref CBM_Boarding> m_aBoarding;
	//! Seconds the boat's last physics step took.
	protected float m_fStepSeconds;
	//! The doors this machine has aimed at clear deck for characters leaving their seats.
	protected ref array<ref CBM_SeatExit> m_aSeatExits;
	//! Where the characters in the boat's seats sit, and the seat being left, while the boat looks
	//! for clear deck.
	protected ref array<vector> m_aSeated;
	//! The tune's drag along the hull per metre, before the handling setting adds its share.
	protected float m_fTuneDrag;
	//! The thrust along the hull the helm's orders gave in this physics step, m/s2, ahead positive.
	protected float m_fStepThrust;
	//! In a ship's wet dock this physics step, where the water moves with the ship and the hull terms that read
	//! the speed over the ground as the speed through the water stay off.
	protected bool m_bInWetDock;
	//! The speed along the hull, the thrust and the length of the last measured step, which the
	//! next step's acceleration answers; no length while the hull is out of the water.
	protected float m_fLastSurge;
	protected float m_fLastThrust;
	protected float m_fLastSeconds;
	//! Running sums of the least-squares fits, each decaying over RESPONSE_SECONDS: the drag along the
	//! hull per metre, and the track's curvature per unit of rudder as a line in the push share, from
	//! sums of rudder squared (TurnSS), times push (TurnPSS) and push squared (TurnPPSS), and of
	//! curvature times rudder (TurnKS) and times push (TurnKPS).
	protected float m_fDragFit;
	protected float m_fDragWeight;
	protected float m_fTurnSS;
	protected float m_fTurnPSS;
	protected float m_fTurnPPSS;
	protected float m_fTurnKS;
	protected float m_fTurnKPS;
	protected bool m_bTurnMeasured;
	//! The share of the full thrust ahead the boat pushed with in the last measured step that did not
	//! push astern.
	protected float m_fPushNow;

	//------------------------------------------------------------------------------------------------
	//! The helm of the boat an entity belongs to: the boat itself or any of its parts. It walks up
	//! from the entity, so a boat placed under a group or an arena is still found.
	static CBM_HelmComponent Find(IEntity entity)
	{
		while (entity)
		{
			CBM_HelmComponent helm = CBM_HelmComponent.Cast(entity.FindComponent(CBM_HelmComponent));
			if (helm)
				return helm;

			entity = entity.GetParent();
		}

		return null;
	}

	//------------------------------------------------------------------------------------------------
	//! The boat a character stands on or is about to land on: the one their deck link names, else the
	//! one within UNDER_FEET_METRES below them, which a vehicle or crate they stand on may ride.
	static IEntity BoatUnder(notnull IEntity character)
	{
		CBM_HelmComponent helm;
		ChimeraCharacter crew = ChimeraCharacter.Cast(character);
		CharacterAnimationComponent animation;
		if (crew)
			animation = crew.GetAnimationComponent();
		if (animation && animation.PhysicsIsLinked())
			helm = Find(animation.GetLinkedEntity());
		if (helm)
			return helm.GetOwner();

		return BoatBelow(character, BOARDING_DECK_ABOVE);
	}

	//------------------------------------------------------------------------------------------------
	//! The boat within UNDER_FEET_METRES below a character, looked for from above metres over their
	//! origin.
	static IEntity BoatBelow(notnull IEntity character, float above)
	{
		TraceParam trace = new TraceParam();
		trace.Start = character.GetOrigin() + vector.Up * above;
		trace.End = character.GetOrigin() - vector.Up * UNDER_FEET_METRES;
		trace.TargetLayers = EPhysicsLayerDefs.FireGeometry;
		trace.Flags = TraceFlags.ENTS;
		CBM_HelmComponent helm;
		if (character.GetWorld().TraceMove(trace, IsBoatPart) < 1)
			helm = Find(trace.TraceEnt);
		if (helm)
			return helm.GetOwner();

		return null;
	}

	//------------------------------------------------------------------------------------------------
	//! Trace filter: a part of any boat.
	protected static bool IsBoatPart(notnull IEntity entity, vector start = "0 0 0", vector direction = "0 0 0")
	{
		return Find(entity) != null;
	}

	//! Whether crashes against this boat use surface-relative closing speed for damage.
	//! Stop at another vehicle in the hierarchy so a car carried on a ship's deck
	//! does not inherit the ship's setting.
	static bool UsesSurfaceRelativeCrashDamage(IEntity entity)
	{
		while (entity)
		{
			CBM_HelmComponent helm = CBM_HelmComponent.Cast(entity.FindComponent(CBM_HelmComponent));
			if (helm)
				return helm.m_bSurfaceRelativeCrashDamage;

			if (Vehicle.Cast(entity))
				return false;

			entity = entity.GetParent();
		}

		return false;
	}

	bool IsPlayerHelmEnabled() { return m_bPlayerHelm; }
	bool IsInfiniteFuelEnabled() { return m_bInfiniteFuel; }
	float GetHandling() { return m_fHandling; }
	bool IsScripted() { return m_bScripted; }
	float GetThrottle() { return m_fThrottle; }
	float GetRudder() { return m_fRudder; }
	float GetPropellerSpinUpSeconds() { return m_fPropellerSpinUpSeconds; }
	float GetPropellerSpinDownSeconds() { return m_fPropellerSpinDownSeconds; }
	float GetPropellerJudder() { return m_fPropellerJudder; }
	float GetPushNow() { return m_fPushNow; }
	float GetLockAngle() { return m_fLockAngle; }
	void SetLockAngle(float lockAngle) { m_fLockAngle = lockAngle; }

	//! Forgets the full revs learned at full throttle, so the push counts from the top revs again as
	//! a fresh boat's does.
	void ForgetFullRevs()
	{
		m_fFullRevs = 0;
		m_fSettledSeconds = 0;
	}

	bool RegisterNavigation(CBM_BoatRouteDriver navigation)
	{
		if (m_Navigation && m_Navigation != navigation && m_Navigation.IsRunning()) return false;
		m_Navigation = navigation;
		return true;
	}

	void UnregisterNavigation(CBM_BoatRouteDriver navigation)
	{
		if (m_Navigation == navigation) m_Navigation = null;
	}

	//! Changes fuel mode on the authority and replicates it to the pilot and observers.
	void SetInfiniteFuelEnabled(bool enabled)
	{
		if (Replication.IsClient() || (m_Rpl && m_Rpl.IsProxy()) || m_bInfiniteFuel == enabled)
			return;
		m_bInfiniteFuel = enabled;
		ApplyFuelMode();
		Replication.BumpMe();
	}

	protected void ApplyFuelMode()
	{
		IEntity owner = GetOwner();
		if (!owner || SCR_Global.IsEditMode())
			return;
		FuelManagerComponent fuel = FuelManagerComponent.Cast(owner.FindComponent(FuelManagerComponent));
		if (fuel)
		{
			array<BaseFuelNode> nodes = {};
			fuel.GetFuelNodesList(nodes);
			foreach (BaseFuelNode node : nodes)
			{
				SCR_FuelNode tank = SCR_FuelNode.Cast(node);
				if (tank)
					tank.CBM_SetInfiniteFuelEnabled(m_bInfiniteFuel);
			}
		}
		SCR_FuelConsumptionComponent consumption = SCR_FuelConsumptionComponent.Cast(owner.FindComponent(SCR_FuelConsumptionComponent));
		if (consumption && m_Controller)
			consumption.SetEnabled(m_Controller.IsEngineOn());
	}

	//------------------------------------------------------------------------------------------------
	//! Sets the handling setting on this machine only. It is not replicated: each machine applies
	//! its own setting where it simulates the boat, so a server call changes a boat no player drives.
	//! \param handling 1, the native tune, to 3, the assisted handling; clamped to that range
	void SetHandling(float handling)
	{
		m_fHandling = Math.Clamp(handling, 1, 3);
		WarnIfNoAssisted();
	}

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Buoyancy = BuoyancyComponent.Cast(owner.FindComponent(BuoyancyComponent));
		if (SCR_Global.IsEditMode())
		{
			ReadNativeTune(owner, false);
			return;
		}

		m_Simulation = VehicleWheeledSimulation.Cast(owner.FindComponent(VehicleWheeledSimulation));
		m_Controller = CarControllerComponent.Cast(owner.FindComponent(CarControllerComponent));
		m_Rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_Damage = SCR_VehicleDamageManagerComponent.Cast(owner.FindComponent(SCR_VehicleDamageManagerComponent));
		m_Lights = BaseLightManagerComponent.Cast(owner.FindComponent(BaseLightManagerComponent));
		if (m_Controller)
			m_Controller.GetOnEngineStop().Insert(DisengageGearbox);

		if (m_Controller && m_Lights)
		{
			m_Controller.GetOnEngineStart().Insert(LightDashboard);
			m_Controller.GetOnEngineStop().Insert(DarkenDashboard);
		}

		ReadNativeTune(owner);
		SetEventMask(owner, EntityEvent.INIT | EntityEvent.SIMULATE);
	}

#ifdef WORKBENCH
	protected vector m_vEditorAngles;
	protected vector m_vEditorPosition;

	void RememberNavigationTransform(IEntitySource src)
	{
		src.Get("angles", m_vEditorAngles);
		src.Get("coords", m_vEditorPosition);
	}

	void PreserveNavigationTransform(WorldEditorAPI api, IEntitySource source)
	{
		vector angles, position;
		source.Get("angles", angles);
		source.Get("coords", position);
		vector previous = m_vEditorAngles;
		vector displacement = m_vEditorPosition - position;
		m_vEditorAngles = angles;
		m_vEditorPosition = position;
		// Exporters normalize unselected clones; their children must keep their local transforms.
		if (!api.IsEntitySelected(source) || api.UndoOrRedoIsRestoring() || (vector.Distance(previous, angles) < 0.001 && displacement.Length() < 0.001)) return;
		float scale = 1;
		source.Get("scale", scale);
		if (scale <= 0) return;
		for (IEntity child = GetOwner().GetChildren(); child; child = child.GetSibling())
		{
			MP_VehicleRouteEntity route = MP_VehicleRouteEntity.Cast(child);
			if (route) route.PreservePositionsOnShipTransform(previous, angles, displacement / scale);
		}
	}
#endif

	override void EOnInit(IEntity owner)
	{
		// Native tank initialization writes its authored quantity before the mode is applied.
		GetGame().GetCallqueue().CallLater(ApplyFuelMode, 0, false);
	}

	bool PlaySequenceHorn(float duration)
	{
		if (Replication.IsClient()) return false;
		// A dedicated server creates no sound components; clients sound the horn from the broadcast.
		if (!System.IsConsoleApp() && !GetOwner().FindComponent(SCR_VehicleSoundComponent)) return false;
		RpcDo_SequenceHorn(duration);
		Rpc(RpcDo_SequenceHorn, duration);
		return true;
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void RpcDo_SequenceHorn(float duration)
	{
		SCR_VehicleSoundComponent sound = SCR_VehicleSoundComponent.Cast(GetOwner().FindComponent(SCR_VehicleSoundComponent));
		if (sound) sound.CBM_PlaySequenceHornLocal(duration);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(ApplyFuelMode);
			GetGame().GetCallqueue().Remove(ReleaseSeatExits);
		}

		if (m_Controller)
			m_Controller.GetOnEngineStop().Remove(DisengageGearbox);

		if (m_Controller && m_Lights)
		{
			m_Controller.GetOnEngineStart().Remove(LightDashboard);
			m_Controller.GetOnEngineStop().Remove(DarkenDashboard);
		}

		super.OnDelete(owner);
	}

	//------------------------------------------------------------------------------------------------
	//! Sets what setting 3 adds from the thrust and drag the buoyancy component authors, so the top
	//! setting stays the assisted handling whatever the native tune. An Assisted value left at 0 keeps
	//! its native one, scaled by Assisted Seconds To Speed or Assisted Turn Scale where those apply.
	protected void ReadNativeTune(IEntity owner, bool warn = true)
	{
		float thrustAhead;
		float thrustAstern;
		vector linearScale;
		vector angularScale;
		array<vector> thrustPoints = {};
		BaseContainer source;
		if (m_Buoyancy)
			source = m_Buoyancy.GetComponentSource(owner);

		if (source)
		{
			source.Get("ThurstForward", thrustAhead);
			source.Get("ThurstReverse", thrustAstern);
			source.Get("HydrodynamicScaleLinear", linearScale);
			source.Get("HydrodynamicScaleAngular", angularScale);
			source.Get("ThrustPoints", thrustPoints);
		}

		m_fNativeAhead = thrustAhead * NATIVE_THRUST_ACCELERATION;
		m_fNativeAstern = thrustAstern * NATIVE_THRUST_ACCELERATION;
		m_iNativeThrustPoints = thrustPoints.Count();
		m_fNativeYawDamping = angularScale[1];
		m_fPreviewSideDrag = linearScale[0] * NATIVE_QUADRATIC_DRAG;
		VehicleWheeledSimulation simulation = VehicleWheeledSimulation.Cast(owner.FindComponent(VehicleWheeledSimulation));
		m_Simulation = simulation;
		m_fPreviewIdleRevs = 0;
		m_fPreviewMaxRevs = 0;
		if (simulation)
		{
			m_fPreviewIdleRevs = simulation.EngineGetRPMIdle();
			m_fPreviewMaxRevs = simulation.EngineGetRPMRedline();
			BaseContainer componentSource = simulation.GetComponentSource(owner);
			BaseContainer wheeled;
			if (componentSource) wheeled = componentSource.GetObject("Simulation");
			BaseContainer engine;
			if (wheeled) engine = wheeled.GetObject("Engine");
			float inertia = 1;
			float friction = simulation.EngineGetPeakTorque();
			if (engine)
			{
				engine.Get("Inertia", inertia);
				engine.Get("Friction", friction);
			}
			// The phantom wheels contribute their solid-disc inertia to the coupled engine.
			for (int wheel = 0; wheel < simulation.WheelCount(); wheel++)
			{
				float radius = simulation.WheelGetRadius(wheel);
				inertia += 0.5 * simulation.WheelGetMass(wheel) * radius * radius;
			}
			m_fPreviewRevsUp = simulation.EngineGetPeakTorque() * 60 / (Math.PI2 * Math.Max(inertia, 0.01));
			m_fPreviewRevsDown = friction * 60 / (Math.PI2 * Math.Max(inertia, 0.01));
		}

		float quadraticDrag = m_fMeasuredQuadraticDrag;
		if (quadraticDrag <= 0)
			quadraticDrag = linearScale[2] * NATIVE_QUADRATIC_DRAG;
		m_fTuneDrag = quadraticDrag;
		m_fNativeTopSpeed = TopSpeed(m_fNativeAhead, quadraticDrag, m_fMeasuredLinearDrag);
		if (warn && m_fRestYawRelief > 0 && m_fNativeTopSpeed <= 0)
			Print(string.Format("CBM_HelmComponent: %1 has Rest Yaw Relief but no native thrust ahead or drag to give a top speed, so its yaw damping stays the native one", OwnerLabel()), LogLevel.WARNING);

		float factor = 1;
		float nativeSeconds = SecondsToSpeed(m_fNativeAhead, quadraticDrag, m_fMeasuredLinearDrag);
		if (m_fAssistedSecondsToSpeed > 0 && m_fMeasuredQuadraticDrag > 0 && nativeSeconds > 0)
			factor = nativeSeconds / m_fAssistedSecondsToSpeed;
		else if (warn && m_fAssistedSecondsToSpeed > 0)
			Print(string.Format("CBM_HelmComponent: %1 has Assisted Seconds To Speed but no Measured Quadratic Drag or native thrust ahead, so setting 3 keeps its native thrust and drag", OwnerLabel()), LogLevel.WARNING);

		m_fAddedAhead = AssistedValue(m_fAssistedAhead, m_fNativeAhead, factor) - m_fNativeAhead;
		m_fAddedAstern = AssistedValue(m_fAssistedAstern, m_fNativeAstern, factor) - m_fNativeAstern;
		m_fAddedQuadraticDrag = AssistedValue(m_fAssistedQuadraticDrag, quadraticDrag, factor) - quadraticDrag;
		m_fAddedLinearDrag = AssistedValue(m_fAssistedLinearDrag, m_fMeasuredLinearDrag, factor) - m_fMeasuredLinearDrag;
		m_bScaledTurn = m_fAssistedTurn == 0 && m_fAssistedTurnScale != 1 && m_fMeasuredTurnRadius > 0;
		if (warn && m_fAssistedTurn == 0 && m_fAssistedTurnScale != 1 && m_fMeasuredTurnRadius <= 0)
			Print(string.Format("CBM_HelmComponent: %1 has Assisted Turn Scale but no Measured Turn Radius, so setting 3 keeps its native turn", OwnerLabel()), LogLevel.WARNING);

		if (warn) WarnIfNoAssisted();
	}

	//------------------------------------------------------------------------------------------------
	//! The value setting 3 uses: the authored assisted value, or with none the native one times factor.
	protected static float AssistedValue(float assisted, float nativeValue, float factor)
	{
		if (assisted != 0)
			return assisted;

		return nativeValue * factor;
	}

	//------------------------------------------------------------------------------------------------
	//! The speed a boat tops out at, m/s, under acceleration ahead, m/s2, slowed by quadratic times its
	//! speed squared and linear times its speed; 0 when it has no thrust ahead or no drag.
	static float TopSpeed(float ahead, float quadratic, float linear)
	{
		if (ahead <= 0)
			return 0;

		if (quadratic <= 0)
		{
			if (linear <= 0)
				return 0;

			return ahead / linear;
		}

		return (Math.Sqrt(linear * linear + 4 * quadratic * ahead) - linear) / (2 * quadratic);
	}

	//------------------------------------------------------------------------------------------------
	//! Seconds a boat takes from rest to 90% of its top speed under acceleration ahead, m/s2, slowed
	//! by quadratic times its speed squared and linear times its speed; 0 when it never gets going.
	static float SecondsToSpeed(float ahead, float quadratic, float linear)
	{
		if (ahead <= 0)
			return 0;

		if (quadratic <= 0)
		{
			if (linear <= 0)
				return 0;

			return Math.Log(10) / linear;
		}

		// dv/dt = -quadratic (v - top)(v - bottom), integrated from rest to 0.9 top.
		float root = Math.Sqrt(linear * linear + 4 * quadratic * ahead);
		float top = (root - linear) / (2 * quadratic);
		float bottom = -(root + linear) / (2 * quadratic);
		float speed = 0.9 * top;
		return Math.Log(top * (speed - bottom) / ((top - speed) * -bottom)) / root;
	}

	//------------------------------------------------------------------------------------------------
	//! The boat's entity name for a warning, or its prefab's where it has none.
	protected string OwnerLabel()
	{
		IEntity owner = GetOwner();
		if (!owner.GetName().IsEmpty())
			return owner.GetName();

		return owner.GetPrefabData().GetPrefabName();
	}

	//------------------------------------------------------------------------------------------------
	//! Logs a warning when the handling setting asks for assisted handling the boat has no values for.
	protected void WarnIfNoAssisted()
	{
		if (m_fHandling <= 1 || m_fAddedAhead != 0 || m_fAddedAstern != 0 || m_fAddedQuadraticDrag != 0 || m_fAddedLinearDrag != 0 || m_fAssistedTurn != 0 || m_bScaledTurn)
			return;

		Print(string.Format("CBM_HelmComponent: %1 has handling %2 but no assisted values, so it keeps its native handling", OwnerLabel(), m_fHandling), LogLevel.WARNING);
	}

	//------------------------------------------------------------------------------------------------
	//! The outboards among the boat's children. They are looked for until one is found, so an ask
	//! before the boat's slots have filled finds them later; a boat with none looks every time.
	array<CBM_OutboardComponent> GetOutboards()
	{
		if (!m_aOutboards)
			m_aOutboards = {};

		if (!m_aOutboards.IsEmpty())
			return m_aOutboards;

		IEntity child = GetOwner().GetChildren();
		while (child)
		{
			CBM_OutboardComponent outboard = CBM_OutboardComponent.Cast(child.FindComponent(CBM_OutboardComponent));
			if (outboard)
				m_aOutboards.Insert(outboard);

			child = child.GetSibling();
		}

		if (!m_aOutboards.IsEmpty() && m_iNativeThrustPoints > 0)
			Print(string.Format("CBM_HelmComponent: %1 has outboards and %2 native thrust points, so it is pushed by both", GetOwner().GetPrefabData().GetPrefabName(), m_iNativeThrustPoints), LogLevel.WARNING);

		return m_aOutboards;
	}

	//------------------------------------------------------------------------------------------------
	//! Takes the helm and attempts a start using native condition, fuel and startup chance.
	//! A seated captain uses the normal input/animation. An empty helm validates eligibility
	//! before using the controller's immediate start, which does not require a driver animation.
	bool StartEngine()
	{
		if (!CanCommand())
			return false;
		if (!m_Controller.OnBeforeEngineStart() || m_Controller.GetEngineDrowned())
			return false;
		if (m_Damage && m_Damage.IsDestroyed()) return false;

		m_bScripted = true;
		if (m_Controller.IsEngineOn())
			return true;
		if (IsCaptainSeated())
			return m_Controller.StartEngine();
		FuelManagerComponent fuel = m_Controller.GetFuelManager();
		if (!m_bInfiniteFuel && fuel && !fuel.HasFuel())
			return false;
		if (Math.RandomFloat(0, 100) >= m_Controller.GetEngineStartupChance())
			return false;

		// Keep the controller's engine state and callbacks in sync. Starting only the simulation
		// leaves native StopEngine (including fuel exhaustion and damage shutdown) ineffective.
		// ForceStart bypasses eligibility, so the native checks and chance must precede it here.
		m_Controller.ForceStartEngine();
		return m_Controller.IsEngineOn();
	}

	//------------------------------------------------------------------------------------------------
	//! Stops the engine and takes the helm; the boat coasts.
	void StopEngine()
	{
		if (!CanCommand())
			return;

		m_bScripted = true;
		m_fThrottle = 0;
		m_Controller.CancelStart();
		if (m_Controller.IsEngineOn())
			m_Controller.StopEngine(false);
	}

	//------------------------------------------------------------------------------------------------
	//! Orders power ahead or astern and takes the helm. The engine must be running for the order
	//! to drive the boat.
	//! \param throttle -1 full astern to 1 full ahead; 0 stops the propulsion
	void SetThrottle(float throttle)
	{
		if (!CanCommand())
			return;

		m_bScripted = true;
		m_fThrottle = Math.Clamp(throttle, -1, 1);
		if (m_fThrottle != 0)
			Wake();
	}

	//------------------------------------------------------------------------------------------------
	//! Orders the rudder and takes the helm.
	//! \param rudder -1 hard to port to 1 hard to starboard
	void SetRudder(float rudder)
	{
		if (!CanCommand())
			return;

		m_bScripted = true;
		m_fRudder = Math.Clamp(rudder, -1, 1);
		if (m_fRudder != 0)
			Wake();
	}

	//------------------------------------------------------------------------------------------------
	//! Queue an order's wake at the vessel physics boundary, including while its body sleeps.
	protected void Wake()
	{
		CBM_ShipMotionComponent motion = CBM_ShipMotionComponent.Cast(GetOwner().FindComponent(CBM_ShipMotionComponent));
		if (motion) motion.Wake();
	}

	//------------------------------------------------------------------------------------------------
	//! Zeroes the orders and gives the helm back; the engine keeps its state. Does nothing while no
	//! script holds the helm.
	void ReleaseHelm()
	{
		if (!m_bScripted || !CanCommand())
			return;

		m_fThrottle = 0;
		m_fRudder = 0;
		ApplyOrders();
		m_bScripted = false;
	}

	//------------------------------------------------------------------------------------------------
	protected bool CanCommand()
	{
		if (Replication.IsClient())
			return false;

		IEntity owner = GetOwner();
		if (!m_Damage)
			m_Damage = SCR_VehicleDamageManagerComponent.Cast(owner.FindComponent(SCR_VehicleDamageManagerComponent));
		if (m_Damage && m_Damage.IsDestroyed())
			return false;
		if (!m_Simulation)
			m_Simulation = VehicleWheeledSimulation.Cast(owner.FindComponent(VehicleWheeledSimulation));

		if (!m_Controller)
			m_Controller = CarControllerComponent.Cast(owner.FindComponent(CarControllerComponent));

		return m_Simulation && m_Controller && m_Simulation.IsValid();
	}

	//------------------------------------------------------------------------------------------------
	//! Carries a spawned character until native deck linking takes over. Seat exits first wait for
	//! native placement, on the character's owner. Never reposition an already linked character.
	void Board(notnull ChimeraCharacter character, bool afterExit = false)
	{
		if (!afterExit && character.GetParent())
			return;
		if (Replication.IsClient() && !afterExit)
			return;
		RplComponent replication = RplComponent.Cast(character.FindComponent(RplComponent));
		if (afterExit && replication && !replication.IsOwner())
			return;

		IEntity owner = GetOwner();
		vector position = character.GetOrigin();
		if (!afterExit)
		{
			TraceParam trace = new TraceParam();
			trace.Start = position + vector.Up * BOARDING_DECK_ABOVE;
			trace.End = position - vector.Up * BOARDING_DECK_BELOW;
			trace.TargetLayers = EPhysicsLayerDefs.FireGeometry;
			trace.Flags = TraceFlags.ENTS;
			float hit = owner.GetWorld().TraceMove(trace, IsOwnPart);
			if (hit < 1)
				position = trace.Start + (trace.End - trace.Start) * hit + vector.Up * BOARDING_DECK_CLEARANCE;

			// The physics step of this frame may come before the boat next carries them.
			character.SetOrigin(position + owner.GetPhysics().GetVelocityAt(position) * m_fStepSeconds);
		}
		vector transform[4];
		owner.GetWorldTransform(transform);
		CBM_Boarding boarding = new CBM_Boarding();
		boarding.m_Character = character;
		boarding.m_vPlace = position.InvMultiply4(transform);
		boarding.m_fCarryEnd = owner.GetWorld().GetWorldTime() + BOARDING_SECONDS * 1000;
		boarding.m_fEnd = boarding.m_fCarryEnd;
		if (!afterExit)
			boarding.m_fEnd = owner.GetWorld().GetWorldTime() + BOARDING_PLACE_SECONDS * 1000;
		boarding.m_bSeatExit = afterExit;
		boarding.m_bAwaitingExit = afterExit;
		if (!m_aBoarding)
			m_aBoarding = {};

		m_aBoarding.Insert(boarding);
	}

	//------------------------------------------------------------------------------------------------
	//! Carries a character the server has just given over to a player. The player's machine moves a
	//! character it takes over on a moving deck, and the server follows. For HANDOVER_SECONDS
	//! the boat puts the character back at their place, where it put them or else where they stand
	//! now, whenever they are more than HANDOVER_SLACK off it. The deck link has them by then, so
	//! it moves them by the engine's teleport, which moves them on the player's machine too.
	//! Server only.
	void HandOver(notnull ChimeraCharacter character)
	{
		if (Replication.IsClient())
			return;

		IEntity owner = GetOwner();
		float now = owner.GetWorld().GetWorldTime();
		CBM_Boarding boarding;
		if (!m_aBoarding)
			m_aBoarding = {};

		foreach (CBM_Boarding known : m_aBoarding)
		{
			if (known.m_Character == character && !known.IsGone(now))
				boarding = known;
		}

		if (!boarding)
		{
			vector transform[4];
			owner.GetWorldTransform(transform);
			boarding = new CBM_Boarding();
			boarding.m_Character = character;
			boarding.m_vPlace = character.GetOrigin().InvMultiply4(transform);
			m_aBoarding.Insert(boarding);
		}

		boarding.m_bHandedOver = true;
		boarding.m_fEnd = now + HANDOVER_SECONDS * 1000;
	}

	//------------------------------------------------------------------------------------------------
	//! Trace filter: the boat and its parts.
	protected bool IsOwnPart(notnull IEntity entity, vector start = "0 0 0", vector direction = "0 0 0")
	{
		return Find(entity) == this;
	}

	//------------------------------------------------------------------------------------------------
	//! Whether the boat still has a character in hand: one it carries to its deck link, or through
	//! the handover to a player.
	bool IsBoarding(IEntity character)
	{
		if (!m_aBoarding)
			return false;

		float now = GetOwner().GetWorld().GetWorldTime();
		foreach (CBM_Boarding boarding : m_aBoarding)
		{
			if (boarding.m_Character == character && boarding.Advance(now, BOARDING_SETTLE_SECONDS * 1000))
				return true;
		}

		return false;
	}

	//------------------------------------------------------------------------------------------------
	//! Aims the doors of a seat at clear deck for the character leaving it. The engine puts a
	//! character who leaves a seat by teleport at the door's place, and where they do not fit there
	//! it raises them until they do: onto the bench before the door, or onto the shoulders of whoever
	//! sits or stands beside it. The deck link carries only a character who stands on the deck, so
	//! from up there a boat under way throws them into the sea. While the door's own place is not
	//! clear, the boat moves it to the nearest clear place on the same deck, and puts it back
	//! EXIT_AIM_SECONDS later. A place bound to a bone is left as it is. The engine reads the place
	//! a few frames after the character leaves the seat, as it puts them down, on the machine that
	//! controls the character: call this there, as they leave.
	void AimSeatExit(notnull IEntity character, notnull BaseCompartmentSlot slot)
	{
		array<PointInfo> points = {};
		IEntity doorOwner = GetSeatExitPoints(slot, points);
		if (!doorOwner)
			return;

		if (!m_aSeatExits)
			m_aSeatExits = {};

		IEntity owner = GetOwner();
		vector doorTransform[4];
		doorOwner.GetWorldTransform(doorTransform);
		vector transform[4];
		owner.GetWorldTransform(transform);
		float now = owner.GetWorld().GetWorldTime();
		foreach (PointInfo point : points)
		{
			if (!point.GetBoneName().IsEmpty())
				continue;

			CBM_SeatExit exit;
			foreach (CBM_SeatExit known : m_aSeatExits)
			{
				if (known.m_Point == point)
					exit = known;
			}

			if (!exit)
			{
				exit = new CBM_SeatExit();
				exit.m_Point = point;
				exit.m_Owner = doorOwner;
				point.GetModelTransform(exit.m_vAuthored);
				m_aSeatExits.Insert(exit);
			}

			// The place the door was last aimed at must not stand in the way of this search.
			exit.m_fEnd = 0;
			vector place = exit.m_vAuthored[3].Multiply4(doorTransform);
			vector aimed[4];
			Math3D.MatrixCopy(exit.m_vAuthored, aimed);
			if (FindClearDeck(character, place))
				aimed[3] = place.InvMultiply4(doorTransform);

			point.Set(doorOwner, string.Empty, aimed);
			exit.m_vPlace = place.InvMultiply4(transform);
			exit.m_fEnd = now + EXIT_AIM_SECONDS * 1000;
		}

		ChimeraCharacter crew = ChimeraCharacter.Cast(character);
		if (crew)
			Board(crew, true);
		GetGame().GetCallqueue().CallLater(ReleaseSeatExits, EXIT_AIM_SECONDS * 1000 + 100);
	}

	//------------------------------------------------------------------------------------------------
	//! The places the engine may put a character at who leaves a seat by teleport: the seat's own
	//! teleport exit point, else that of each of its doors, else the entry point of a door that lets
	//! out by teleport.
	//! \return the entity the places belong to, or null without any
	IEntity GetSeatExitPoints(notnull BaseCompartmentSlot slot, notnull array<PointInfo> points)
	{
		BaseCompartmentManagerComponent manager = slot.GetManager();
		if (!manager)
			return null;

		PointInfo seatPoint = slot.GetOverridenExitTeleportPointInfo();
		if (seatPoint)
			points.Insert(seatPoint);

		array<int> doors = {};
		if (!seatPoint)
			slot.GetAvailableDoorIndices(doors);

		foreach (int door : doors)
		{
			CompartmentDoorInfo info = manager.GetDoorInfo(door);
			if (!info)
				continue;

			PointInfo point = info.GetExitTeleportPointInfo();
			if (!point && info.UseTeleportForGetOut())
				point = info.GetEntryPointInfo();

			if (point && !points.Contains(point))
				points.Insert(point);
		}

		if (points.IsEmpty())
			return null;

		return manager.GetOwner();
	}

	//------------------------------------------------------------------------------------------------
	//! Puts back the place of each door whose time is up.
	protected void ReleaseSeatExits()
	{
		if (!m_aSeatExits)
			return;

		float now = GetOwner().GetWorld().GetWorldTime();
		for (int index = m_aSeatExits.Count() - 1; index >= 0; index--)
		{
			CBM_SeatExit exit = m_aSeatExits[index];
			if (now < exit.m_fEnd)
				continue;

			if (exit.m_Point && exit.m_Owner)
				exit.m_Point.Set(exit.m_Owner, string.Empty, exit.m_vAuthored);

			m_aSeatExits.Remove(index);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Looks for the clear place on a door's deck nearest the door's own place. The engine puts a
	//! player's character down at the place it reads, on the player's machine, but a character the
	//! server controls up to EXIT_TRAIL_STEPS physics steps of the boat's travel behind it, so for
	//! such a character the place must be clear that far behind it too. A crowded deck may have no
	//! such place, and the door's own place then puts the character on top of someone, so the boat
	//! settles for less in turn: a place clear of those who stand but beside a seat, then one with
	//! just room for a capsule.
	//! \param[in,out] place the door's place in the world; the clear place found, on the deck
	//! \return false with the door's own place clear, or with no clear place within reach
	protected bool FindClearDeck(notnull IEntity character, inout vector place)
	{
		IEntity owner = GetOwner();
		vector transform[4];
		owner.GetWorldTransform(transform);
		vector door = place.InvMultiply4(transform);
		float level = door[1];
		vector deck;
		if (FindDeck(place, deck))
			level = deck.InvMultiply4(transform)[1];

		// The character still sits where their own seat is, and its back and arms are in the way too.
		m_aSeated = {character.GetOrigin()};
		AddSeated(owner, character);
		vector halfStep;
		if (m_Rpl && m_Rpl.Role() == RplRole.Authority && GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(character) == 0)
			halfStep = owner.GetPhysics().GetVelocityAt(place) * (m_fStepSeconds * 0.5);

		int trail;
		if (halfStep.Length() > BOARDING_DECK_CLEARANCE)
			trail = Math.Round(EXIT_TRAIL_STEPS * 2);

		int ring = FindClearRing(character, door, level, transform, STANDING_APART, true, halfStep, trail, deck);
		if (ring < 0)
			ring = FindClearRing(character, door, level, transform, STANDING_APART, false, halfStep, trail, deck);

		if (ring < 0)
			ring = FindClearRing(character, door, level, transform, STANDING_TIGHT, false, halfStep, trail, deck);

		if (ring <= 0)
			return false;

		place = deck + vector.Up * BOARDING_DECK_CLEARANCE;
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Searches the places EXIT_STEP apart around a door's place, in the boat's own space, ring by
	//! ring out to EXIT_REACH, for the nearest that is clear, and clear every half step of the
	//! boat's travel behind it for trail half steps.
	//! \param[in] apart how near another character it may lie
	//! \param[in] seated whether a character in a seat counts as one
	//! \param[out] clear the place found, on the deck
	//! \return the ring it lies in, 0 for the door's own place, or -1 with none
	protected int FindClearRing(notnull IEntity character, vector door, float level, vector transform[4], float apart, bool seated, vector halfStep, int trail, out vector clear)
	{
		int rings = Math.Round(EXIT_REACH / EXIT_STEP);
		for (int ring = 0; ring <= rings; ring++)
		{
			bool found;
			float nearest;
			for (int across = -ring; across <= ring; across++)
			{
				for (int along = -ring; along <= ring; along++)
				{
					// The ring is the outline of the square, and only a nearer place betters the one found.
					float distance = across * across + along * along;
					if ((Math.AbsInt(across) != ring && Math.AbsInt(along) != ring) || (found && distance >= nearest))
						continue;

					vector candidate = (door + Vector(across * EXIT_STEP, 0, along * EXIT_STEP)).Multiply4(transform);
					vector deck;
					bool free = IsClearDeck(character, candidate, level, transform, apart, seated, deck);
					for (float behind = 1; free && behind <= trail; behind += 1)
					{
						vector trailing;
						free = IsClearDeck(character, candidate - halfStep * behind, level, transform, apart, seated, trailing);
					}

					if (!free)
						continue;

					found = true;
					nearest = distance;
					clear = deck;
				}
			}

			if (found)
				return ring;
		}

		return -1;
	}

	//------------------------------------------------------------------------------------------------
	//! Whether a character can stand at a place: the boat's deck lies under it and beside it, level
	//! with the door's deck within EXIT_DECK_STEP, nothing a character collides with reaches into
	//! the room a standing character takes, and no other character stands, or is about to be put
	//! down from a seat, or with seated sits, within apart metres. A player who stood 0.7 m from a
	//! passenger seated on the '79 Catalina's bow cushion was lifted off the deck in a turn, and
	//! thrown.
	//! \param[in] level the height of the door's deck in the boat's own space
	//! \param[out] deck the place on the deck
	protected bool IsClearDeck(notnull IEntity character, vector place, float level, vector transform[4], float apart, bool seated, out vector deck)
	{
		if (!FindDeck(place, deck) || Math.AbsFloat(deck.InvMultiply4(transform)[1] - level) > EXIT_DECK_STEP)
			return false;

		BaseWorld world = GetOwner().GetWorld();
		float now = world.GetWorldTime();
		foreach (CBM_SeatExit exit : m_aSeatExits)
		{
			if (now < exit.m_fEnd && vector.Distance(exit.m_vPlace.Multiply4(transform), deck) < apart)
				return false;
		}

		foreach (vector seat : m_aSeated)
		{
			vector between = seat - deck;
			float height = between[1];
			between[1] = 0;
			if (seated && Math.AbsFloat(height) < STANDING_DECKS_APART && between.Length() < apart)
				return false;
		}

		array<vector> sides = {transform[0], transform[0] * -1, transform[2], transform[2] * -1};
		foreach (vector side : sides)
		{
			vector beside;
			if (!FindDeck(deck + side * STANDING_RADIUS, beside) || Math.AbsFloat(beside.InvMultiply4(transform)[1] - level) > EXIT_DECK_STEP)
				return false;
		}

		TraceSphere room = new TraceSphere();
		room.LayerMask = EPhysicsLayerDefs.Character;
		room.Flags = TraceFlags.ENTS;
		room.Exclude = character;
		array<float> heights = {STANDING_ROOM_LOW, STANDING_ROOM_MIDDLE, STANDING_ROOM_HIGH};
		foreach (float height : heights)
		{
			room.Start = deck + vector.Up * height;
			room.Radius = STANDING_RADIUS;
			if (world.TracePosition(room, null) < 0)
				return false;

			// A standing character is as wide as the room, so its middle is that much farther off.
			room.Radius = apart - STANDING_RADIUS;
			if (world.TracePosition(room, IsStanding) < 0)
				return false;
		}

		return true;
	}


	//------------------------------------------------------------------------------------------------
	//! Notes where the characters in the seats of a part of the boat, and of its parts, sit, but for
	//! the one who is leaving.
	protected void AddSeated(IEntity part, IEntity leaving)
	{
		BaseCompartmentManagerComponent manager = BaseCompartmentManagerComponent.Cast(part.FindComponent(BaseCompartmentManagerComponent));
		if (manager)
		{
			array<BaseCompartmentSlot> slots = {};
			manager.GetCompartments(slots);
			foreach (BaseCompartmentSlot slot : slots)
			{
				IEntity occupant = slot.GetOccupant();
				if (occupant && occupant != leaving)
					m_aSeated.Insert(occupant.GetOrigin());
			}
		}

		IEntity child = part.GetChildren();
		while (child)
		{
			AddSeated(child, leaving);
			child = child.GetSibling();
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Trace filter: a character who is in no seat.
	protected bool IsStanding(notnull IEntity entity, vector start = "0 0 0", vector direction = "0 0 0")
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(entity);
		return character && !character.IsInVehicle();
	}

	//------------------------------------------------------------------------------------------------
	//! The boat's deck under a place in the world, from EXIT_DECK_ABOVE above it to EXIT_DECK_BELOW
	//! below it.
	protected bool FindDeck(vector place, out vector deck)
	{
		TraceParam trace = new TraceParam();
		trace.Start = place + vector.Up * EXIT_DECK_ABOVE;
		trace.End = place - vector.Up * EXIT_DECK_BELOW;
		trace.TargetLayers = EPhysicsLayerDefs.FireGeometry;
		trace.Flags = TraceFlags.ENTS;
		float hit = GetOwner().GetWorld().TraceMove(trace, IsOwnPart);
		if (hit >= 1)
			return false;

		deck = trace.Start + (trace.End - trace.Start) * hit;
		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected bool IsCaptainSeated()
	{
		if (m_Navigation && m_Navigation.UsesScriptedControls()) return false;
		PilotCompartmentSlot captain = m_Controller.GetPilotCompartmentSlot();
		return captain && captain.GetOccupant();
	}

	//------------------------------------------------------------------------------------------------
	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		if (m_Damage && m_Damage.IsDestroyed())
		{
			ClearEventMask(owner, EntityEvent.SIMULATE);
			return;
		}
		m_fStepSeconds = timeSlice;
		CarryBoarding(owner, timeSlice);
	}

	void PrepareNavigation(float timeSlice)
	{
		// Native input resets the reverse-key throttle between steps; restore it before engine simulation.
		if (m_Simulation && m_bBrakeThrottle)
			m_Simulation.SetThrottle(m_Simulation.GetBrake());
		if (!m_Navigation || !m_Controller || !m_Simulation) return;
		m_Navigation.Drive(timeSlice);
		if (m_bScripted && !IsCaptainSeated()) ApplyOrders();
	}

	void ContributeMotion(CBM_VesselStep step)
	{
		if (!m_Controller || !m_Simulation) return;
		float timeSlice = step.Seconds;
		if (m_Damage && m_Damage.IsDestroyed())
		{
			m_fThrottle = 0;
			m_fRudder = 0;
			m_bScripted = false;
			m_bBrakeThrottle = false;
			m_fPushSpin = 0;
			SetPushShare(0, timeSlice);
			m_Simulation.SetThrottle(0);
			m_Simulation.SetSteering(0);
			return;
		}
		if (m_bScripted && !IsCaptainSeated())
			ApplyOrders();

		m_fStepThrust = 0;
		m_bInWetDock = CBM_WetDockComponent.Holds(step.Pose[3], GetOwner());
		PushOutboards(step);
		if (!m_bInWetDock)
		{
			ApplyAsternDrag(step);
			ResistDrift(step);
			RelieveYaw(step);
		}
		ApplyHandling(step);
		MeasureResponse(step);
	}

	//------------------------------------------------------------------------------------------------
	//! Puts each character the boat has in hand where their place will be once the physics step is
	//! done: one the deck link has not taken or has just taken, and one given over who has strayed.
	protected void CarryBoarding(IEntity owner, float timeSlice)
	{
		if (!m_aBoarding || m_aBoarding.IsEmpty())
			return;

		Physics physics = owner.GetPhysics();
		vector transform[4];
		owner.GetWorldTransform(transform);
		float now = owner.GetWorld().GetWorldTime();
		for (int index = m_aBoarding.Count() - 1; index >= 0; index--)
		{
			CBM_Boarding boarding = m_aBoarding[index];
			if (boarding.IsGone(now))
			{
				m_aBoarding.Remove(index);
				continue;
			}

			if (boarding.m_bAwaitingExit)
			{
				CompartmentAccessComponent access = boarding.m_Character.GetCompartmentAccessComponent();
				if (access && (access.IsInCompartment() || access.IsGettingOut()))
					continue;
				vector deck;
				if (!FindDeck(boarding.m_Character.GetOrigin(), deck))
					continue;
				boarding.m_vPlace = boarding.m_Character.GetOrigin().InvMultiply4(transform);
				boarding.m_bAwaitingExit = false;
			}
			if (!boarding.Advance(now, BOARDING_SETTLE_SECONDS * 1000))
				continue;

			// A character lifted back up off the deck would fall to it, and a falling character is not carried.
			vector place = boarding.m_vPlace;
			place[1] = Math.Min(place[1], boarding.m_Character.GetOrigin().InvMultiply4(transform)[1]);
			vector position = place.Multiply4(transform);
			vector step = physics.GetVelocityAt(position) * timeSlice;
			if (!boarding.m_bHandedOver)
			{
				// SetOrigin throws a linked character far off the boat; the link carries them now.
				if (!boarding.IsLinked())
				{
					boarding.m_Character.SetOrigin(position + step);
					continue;
				}
				// The link holds the character against its own trailing copy of the boat, ahead of their place.
				// Put them back once, less the step a teleport lands a linked character ahead.
				if (boarding.m_bPutBack)
					continue;
				boarding.m_bPutBack = true;
				position += VDEP_SpawnSurface.GetLinkLag(boarding.m_Character, owner) - step;
			}
			else
			{
				position += step;
				if (vector.Distance(boarding.m_Character.GetOrigin(), position) <= HANDOVER_SLACK)
					continue;
			}

			vector target[4];
			boarding.m_Character.GetWorldTransform(target);
			target[3] = position;
			boarding.m_Character.Teleport(target);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Puts the gearbox in neutral as the engine stops.
	protected void DisengageGearbox()
	{
		if (!m_Simulation || !m_Simulation.IsValid())
			return;

		int neutral = m_Simulation.GearboxGearsCount() - m_Simulation.GearboxForwardGearsCount() - 1;
		if (m_Simulation.GetGear() != neutral)
			m_Simulation.SetGear(neutral);
	}

	//------------------------------------------------------------------------------------------------
	//! Turns the dashboard lights on as the engine starts, on the authority.
	protected void LightDashboard()
	{
		if (m_Rpl && m_Rpl.Role() == RplRole.Authority)
			m_Lights.SetLightsState(ELightType.Dashboard, true);
	}

	//------------------------------------------------------------------------------------------------
	//! Turns the dashboard lights off as the engine stops, on the authority.
	protected void DarkenDashboard()
	{
		if (m_Rpl && m_Rpl.Role() == RplRole.Authority)
			m_Lights.SetLightsState(ELightType.Dashboard, false);
	}

	//------------------------------------------------------------------------------------------------
	//! The outboards' push as a signed share of full push, from -1 full astern to 1 full ahead: the
	//! owner's own where this machine owns the boat, otherwise the one the server replicates.
	float GetPushShare()
	{
		if (!m_Rpl || m_Rpl.IsOwner())
			return m_fPushShare;

		return m_fReplicatedPushShare;
	}

	//------------------------------------------------------------------------------------------------
	//! Keeps the push share computed here and, on the machine that owns the boat, sends it on while it
	//! differs from the replicated share by PUSH_SHARE_STEP, or at all at rest at 0 and at full push at
	//! 1 or -1, where the propeller shows a change of its own, at most every PUSH_SHARE_INTERVAL: the
	//! server sets it for replication itself, an owning client asks the server to. Comparing with the
	//! replicated share, not with the last share sent, resends a change the unreliable RPC lost, and
	//! lets a server that owns the boat again replace the share its last captain left. A change held
	//! back by the interval goes in a later step, since the share is set every step.
	protected void SetPushShare(float share, float timeSlice)
	{
		m_fPushShare = share;
		m_fSinceSentPushShare += timeSlice;
		if (!m_Rpl || !m_Rpl.IsOwner() || share == m_fReplicatedPushShare || m_fSinceSentPushShare < PUSH_SHARE_INTERVAL)
			return;

		if (Math.AbsFloat(share - m_fReplicatedPushShare) < PUSH_SHARE_STEP && share != 0 && Math.AbsFloat(share) != 1)
			return;

		m_fSinceSentPushShare = 0;
		if (m_Rpl.Role() == RplRole.Authority)
		{
			m_fReplicatedPushShare = share;
			Replication.BumpMe();
		}
		else
		{
			Rpc(RpcAsk_SetPushShare, share);
		}
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Unreliable, RplRcver.Server)]
	protected void RpcAsk_SetPushShare(float share)
	{
		m_fReplicatedPushShare = Math.Clamp(share, -1, 1);
		Replication.BumpMe();
	}

	//------------------------------------------------------------------------------------------------
	//! The power the native thrust's law gives from the simulation's controls: with the engine
	//! running, a throttle over 0.04 gives the share of peak-power revs the engine turns, up to all
	//! of it, and with no throttle a brake over 0.04 gives full astern unless a player holds the
	//! throttle; a reverse gear swaps ahead and astern. A boat without outboards is pushed by native
	//! thrust points under this law, and the helm measures its push by it.
	//! \return -1, full astern, to 1, full ahead; 0 with the engine off or no order
	float GetNativePower()
	{
		if (!m_Simulation || !m_Simulation.EngineIsOn())
			return 0;

		float power;
		if (m_Simulation.GetThrottle() > NATIVE_ORDER_THRESHOLD)
			power = Math.Clamp(m_Simulation.EngineGetRPM() / m_Simulation.EngineGetRPMPeakPower(), 0, 1);
		else if (!m_bHeldThrottle && m_Simulation.GetBrake() > NATIVE_ORDER_THRESHOLD)
			power = -1;

		int neutral = m_Simulation.GearboxGearsCount() - m_Simulation.GearboxForwardGearsCount() - 1;
		if (m_Simulation.GetGear() < neutral)
			power = -power;

		return power;
	}

	//------------------------------------------------------------------------------------------------
	//! Pushes the boat at each outboard with an even share of the native tune's thrust, by a
	//! propeller's law: from any throttle the propeller turns with the engine, at the share of its
	//! full speed that the engine's revs are of the revs it settles at under full throttle, and
	//! pushes by the square of that share. An engine given more than its rated power, as a boost
	//! gives it, turns past those revs and pushes harder by the same law, and its full revs are
	//! learned only at its rated power or less. Each push turns with the simulation's steering. Engine
	//! damage scales the push by the native engine efficiency, as it scales the assisted thrust. Every
	//! outboard also gets its rudder force every step, the coasting rudder's share left by the push,
	//! and an outboard that is a CBM_PodComponent its half of a pivot while the engine runs with
	//! neither throttle nor brake ordered.
	protected void PushOutboards(CBM_VesselStep step)
	{
		IEntity owner = GetOwner();
		float timeSlice = step.Seconds;
		array<CBM_OutboardComponent> outboards = GetOutboards();
		if (outboards.IsEmpty())
		{
			// The native thrust pushes this boat, by the law GetNativePower follows.
			float nativePower = GetNativePower();
			m_fStepThrust = nativePower * m_fNativeAhead;
			if (nativePower < 0)
				m_fStepThrust = nativePower * m_fNativeAstern;

			m_fOverRevPush = 1;
			return;
		}

		// A brake order is full astern, and revs the engine through the throttle written here.
		bool braked = !m_bHeldThrottle && m_Simulation.EngineIsOn() && m_Simulation.GetBrake() > NATIVE_ORDER_THRESHOLD;
		float throttle = m_Simulation.GetThrottle();
		bool ordered = !braked && !m_bBrakeThrottle && m_Simulation.EngineIsOn() && throttle > 0;
		// The propeller turns at full speed at the revs the engine settles at under full throttle.
		// They count from the second step at full throttle, once a running engine has begun to answer
		// it, above the engine's peak-power revs, which a starting engine held by its starter has not
		// reached, and once they have stayed settled for SETTLED_SECONDS.
		float revs = m_Simulation.EngineGetRPM();
		if (m_fFullRevs <= 0)
			m_fFullRevs = m_Simulation.EngineGetRPMRedline();
		bool overpowered = m_Simulation.EngineGetPeakPowerState() > m_Simulation.EngineGetPeakPower();
		bool settled = Math.AbsFloat(revs - m_fLastRevs) <= SETTLED_REVS_RATE * timeSlice;
		if (!overpowered && ordered && throttle >= FULL_THROTTLE && m_fLastThrottle >= FULL_THROTTLE && settled && revs >= m_Simulation.EngineGetRPMPeakPower())
			m_fSettledSeconds += timeSlice;
		else
			m_fSettledSeconds = 0;

		if (m_fSettledSeconds >= SETTLED_SECONDS)
			m_fFullRevs = revs;

		// Below its peak-power revs a running engine in gear climbs at a steady rate at full throttle,
		// the rate the stopping distance builds the push astern at.
		int neutral = m_Simulation.GearboxGearsCount() - m_Simulation.GearboxForwardGearsCount() - 1;
		bool running = m_Simulation.EngineIsOn() && m_fLastRevs >= m_Simulation.EngineGetRPMIdle();
		if (!overpowered && running && m_Simulation.GetGear() != neutral && throttle >= FULL_THROTTLE && m_fLastThrottle >= FULL_THROTTLE && revs < m_Simulation.EngineGetRPMPeakPower())
		{
			float keep = 1 - timeSlice / RESPONSE_SECONDS;
			m_fClimbRevs = m_fClimbRevs * keep + revs - m_fLastRevs;
			m_fClimbSeconds = m_fClimbSeconds * keep + timeSlice;
		}

		m_fLastRevs = revs;
		m_fLastThrottle = throttle;

		// The propeller's signed share of its full speed, and how far past it an overpowered engine turns.
		float speed;
		float overRev = 1;
		if (braked)
		{
			speed = -1;
		}
		else if (ordered && m_fFullRevs > 0)
		{
			speed = Math.Clamp(revs / m_fFullRevs, 0, 1);
			if (overpowered)
				overRev = Math.Max(revs / m_fFullRevs, 1);
		}

		if (braked)
			m_Simulation.SetThrottle(m_Simulation.GetBrake());
		else if (m_bBrakeThrottle)
			m_Simulation.SetThrottle(0);

		m_bBrakeThrottle = braked;

		if (m_Simulation.GetGear() < neutral)
			speed = -speed;

		// A reversed order pushes nothing until the propeller has run down to rest.
		if (speed * m_fPushSpin < 0)
			speed = 0;

		m_fPushSpin = CBM_PropellerComponent.CloseSpin(m_fPushSpin, speed, timeSlice, m_fPropellerSpinUpSeconds, m_fPropellerSpinDownSeconds);
		float power = speed * Math.AbsFloat(speed);
		SetPushShare(power, timeSlice);

		float ahead = m_fNativeAhead / outboards.Count();
		float astern = m_fNativeAstern / outboards.Count();
		if (m_Damage)
		{
			ahead *= m_Damage.GetEngineEfficiency();
			astern *= m_Damage.GetEngineEfficiency();
		}

		float acceleration = power * ahead;
		if (power < 0)
			acceleration = power * astern;
		m_fOverRevPush = overRev * overRev;
		acceleration *= m_fOverRevPush;
		m_fStepThrust = acceleration * outboards.Count();

		bool noOrder = m_Simulation.EngineIsOn() && !braked && m_Simulation.GetThrottle() <= 0;
		float steering = m_Simulation.GetSteering();
		float rudder = m_fCoastingRudder * (1 - Math.AbsFloat(power));
		foreach (CBM_OutboardComponent outboard : outboards)
		{
			if (power != 0)
				outboard.Push(owner, step, acceleration, steering);

			if (!m_bInWetDock)
				outboard.Rudder(owner, step, steering, rudder);
			CBM_PodComponent pod = CBM_PodComponent.Cast(outboard);
			if (pod && noOrder)
				pod.Pivot(owner, step, ahead, astern, steering);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Slows a boat moving astern by its astern drag, along the hull, while the hull is in the water.
	protected void ApplyAsternDrag(CBM_VesselStep step)
	{
		if (m_fAsternDrag <= 0 || !m_Buoyancy || !m_Buoyancy.IsInWater())
			return;

		float surge = vector.Dot(step.Velocity, step.Pose[2]);
		if (surge < 0)
			step.AddImpulse(step.Pose[2] * (m_fAsternDrag * surge * surge * step.Mass * step.Seconds));
	}

	//------------------------------------------------------------------------------------------------
	//! Pushes back across the hull on a boat moving along its length at a drift angle, as a keel does,
	//! by its drift resistance times its sideways speed and its speed along the hull, while the hull is
	//! in the water.
	protected void ResistDrift(CBM_VesselStep step)
	{
		if (m_fDriftResistance <= 0 || !m_Buoyancy || !m_Buoyancy.IsInWater())
			return;

		float surge = vector.Dot(step.Velocity, step.Pose[2]);
		float sway = vector.Dot(step.Velocity, step.Pose[0]);
		// One step takes off no more sideways speed than there is.
		float share = Math.Min(m_fDriftResistance * Math.AbsFloat(surge) * step.Seconds, 1);
		step.AddImpulse(step.Pose[0] * (-sway * share * step.Mass));
	}

	//------------------------------------------------------------------------------------------------
	//! Gives the boat's yaw back the share of the native yaw damping the hull does not keep, while the
	//! hull is in the water. A hull resists a turn by the water passing it: it keeps the share of the
	//! damping that its speed through the water, counting the speed its ends turn at, is of the native
	//! tune's top speed, never less than its rest yaw relief leaves. Moving astern it keeps no more than
	//! its astern yaw relief leaves, which comes in over the first ASTERN_RELIEF_SPEED of sternway.
	protected void RelieveYaw(CBM_VesselStep step)
	{
		if ((m_fRestYawRelief <= 0 && m_fAsternYawRelief <= 0) || !m_Buoyancy || !m_Buoyancy.IsInWater())
			return;

		float yawRate = vector.Dot(step.Angular, step.Pose[1]);
		float kept = 1;
		if (m_fRestYawRelief > 0 && m_fNativeTopSpeed > 0)
		{
			if (m_fHalfLength <= 0)
			{
				vector mins, maxs;
				GetOwner().GetBounds(mins, maxs);
				m_fHalfLength = (maxs[2] - mins[2]) * 0.5;
			}

			float speed = vector.DistanceXZ(step.Velocity, vector.Zero);
			float ends = yawRate * m_fHalfLength;
			kept = Math.Clamp(Math.Sqrt(speed * speed + ends * ends) / m_fNativeTopSpeed, 1 - m_fRestYawRelief, 1);
		}

		float surge = vector.Dot(step.Velocity, step.Pose[2]);
		if (surge < 0)
			kept = Math.Min(kept, 1 - m_fAsternYawRelief * Math.Min(-surge / ASTERN_RELIEF_SPEED, 1));

		float relief = (1 - kept) * m_fNativeYawDamping * step.Seconds;
		step.AngularDelta += step.Pose[1] * (yawRate * Math.Min(relief, 1));
	}

	//------------------------------------------------------------------------------------------------
	//! Adds the share of the assisted thrust, drag and turn the handling setting asks for, while the
	//! hull is in the water. Thrust follows the simulation's throttle and gear, as the native thrust
	//! does, and the turn its steering and the speed through the water, as a rudder's does. Assisted
	//! Turn Scale instead holds the boat to the yaw of its scaled radius ahead, eased in over
	//! TURN_IN_SECONDS, never easing a turn the native tune makes tighter.
	protected void ApplyHandling(CBM_VesselStep step)
	{
		float blend = (m_fHandling - 1) * 0.5;
		if (blend <= 0 || !m_Buoyancy || !m_Buoyancy.IsInWater())
		{
			m_fScaledYawRate = 0;
			return;
		}

		float surge = vector.Dot(step.Velocity, step.Pose[2]);
		float acceleration;
		if (!m_bInWetDock)
			acceleration = -m_fAddedQuadraticDrag * surge * Math.AbsFloat(surge) - m_fAddedLinearDrag * surge;
		float thrust;
		if (m_Simulation.EngineIsOn())
		{
			float efficiency = 1;
			if (m_Damage) efficiency = m_Damage.GetEngineEfficiency();
			int neutral = m_Simulation.GearboxGearsCount() - m_Simulation.GearboxForwardGearsCount() - 1;
			int gear = m_Simulation.GetGear();
			// The throttle a brake order opens is no order ahead.
			if (!m_bBrakeThrottle && gear > neutral)
				thrust = m_Simulation.GetThrottle() * m_fAddedAhead * efficiency;
			else if (!m_bBrakeThrottle && gear < neutral)
				thrust = -m_Simulation.GetThrottle() * m_fAddedAstern * efficiency;
		}

		thrust *= m_fOverRevPush;
		m_fStepThrust += blend * thrust;
		step.AddImpulse(step.Pose[2] * (blend * (acceleration + thrust) * step.Mass * step.Seconds));
		if (m_bInWetDock)
		{
			m_fScaledYawRate = 0;
			return;
		}

		float steering = m_Simulation.GetSteering();
		if (!m_bScaledTurn)
		{
			step.AngularDelta += step.Pose[1] * (blend * m_fAssistedTurn * steering * surge * step.Seconds);
			return;
		}

		// The turn rate of a circle at the speed over the water: a boat turning hard slides wide of its
		// heading, and its radius is measured from that speed too.
		float target;
		if (surge > 0)
		{
			vector velocity = step.Velocity;
			velocity[1] = 0;
			target = steering * velocity.Length() * (1 + blend * (m_fAssistedTurnScale - 1)) / m_fMeasuredTurnRadius;
		}

		float most = Math.Max(Math.AbsFloat(target), Math.AbsFloat(m_fScaledYawRate)) * step.Seconds / TURN_IN_SECONDS;
		m_fScaledYawRate += Math.Clamp(target - m_fScaledYawRate, -most, most);
		float gap = m_fScaledYawRate - vector.Dot(step.Angular, step.Pose[1]);
		if (gap * m_fScaledYawRate > 0)
			step.AngularDelta += step.Pose[1] * gap;
	}

	//------------------------------------------------------------------------------------------------
	//! Writes the orders into the simulation. Astern power needs a reverse gear and ahead power a
	//! forward one; the gearbox lists reverse gears first, then neutral, then the forward gears.
	protected void ApplyOrders()
	{
		int neutral = m_Simulation.GearboxGearsCount() - m_Simulation.GearboxForwardGearsCount() - 1;
		int gear = neutral;
		if (m_fThrottle > 0)
			gear = neutral + 1;
		else if (m_fThrottle < 0)
			gear = neutral - 1;

		if (m_Simulation.GetGear() != gear)
			m_Simulation.SetGear(gear);

		m_Simulation.SetThrottle(Math.AbsFloat(m_fThrottle));
		m_Simulation.SetSteering(m_fRudder);
	}

	//------------------------------------------------------------------------------------------------
	//! Fits the boat's response while its hull is in the water: the drag along the hull, from the
	//! thrust the last step's orders gave less the acceleration the hull got, and the curvature of its
	//! track, its yaw rate over its speed, a unit of rudder gives. Each fit forgets over
	//! RESPONSE_SECONDS of what it measures, so engine damage, flooding and the sea show in it as they
	//! come, and it holds while there is nothing to measure.
	protected void MeasureResponse(CBM_VesselStep step)
	{
		float surge = vector.Dot(step.Velocity, step.Pose[2]);
		float keep = 1 - step.Seconds / RESPONSE_SECONDS;
		if (!m_Buoyancy || !m_Buoyancy.IsInWater())
		{
			m_fLastSeconds = 0;
			return;
		}

		// The step's mean speed, not its starting speed: that shares its jitter with the change in
		// speed, which would read as drag that grows with the physics rate.
		float middle = (surge + m_fLastSurge) * 0.5;
		if (m_fLastSeconds > 0 && Math.AbsFloat(middle) >= DRAG_MIN_SPEED)
		{
			float drag = m_fLastThrust - (surge - m_fLastSurge) / m_fLastSeconds;
			float square = middle * Math.AbsFloat(middle);
			m_fDragFit = m_fDragFit * keep + drag * square * step.Seconds;
			m_fDragWeight = m_fDragWeight * keep + square * square * step.Seconds;
		}

		float rudder = m_Simulation.GetSteering();
		float full = GetFullThrust(true);
		if (m_fStepThrust >= 0 && full > 0)
			m_fPushNow = Math.Min(m_fStepThrust / full, 1);

		// A hull turning hard skids wide of its heading, so its track's radius is its speed over the
		// water, not along the hull, over its yaw rate. Sternway and a push astern turn it against the
		// rudder, so only headway with no push astern counts.
		if (Math.AbsFloat(rudder) >= TURN_MIN_RUDDER && surge >= TURN_MIN_SPEED && m_fStepThrust >= 0)
		{
			float curvature = vector.Dot(step.Angular, step.Pose[1]) / vector.DistanceXZ(step.Velocity, vector.Zero);
			float rudderSq = rudder * rudder * step.Seconds;
			m_fTurnSS = m_fTurnSS * keep + rudderSq;
			m_fTurnPSS = m_fTurnPSS * keep + m_fPushNow * rudderSq;
			m_fTurnPPSS = m_fTurnPPSS * keep + m_fPushNow * m_fPushNow * rudderSq;
			m_fTurnKS = m_fTurnKS * keep + curvature * rudder * step.Seconds;
			m_fTurnKPS = m_fTurnKPS * keep + curvature * m_fPushNow * rudder * step.Seconds;
			if (m_fTurnSS >= TURN_MIN_WEIGHT)
				m_bTurnMeasured = true;
		}


		m_fLastSurge = surge;
		m_fLastThrust = m_fStepThrust;
		m_fLastSeconds = step.Seconds;
	}

	//------------------------------------------------------------------------------------------------
	//! Full thrust ahead or astern now, m/s2: the native tune's and the handling setting's assisted
	//! share, with the engine's damage where the helm applies it. The native thrust's law ignores it.
	protected float GetFullThrust(bool ahead)
	{
		float tune = m_fNativeAstern;
		if (ahead)
			tune = m_fNativeAhead;

		if (m_Damage && m_aOutboards && !m_aOutboards.IsEmpty())
			tune *= m_Damage.GetEngineEfficiency();

		return tune + GetAssistedThrust(ahead);
	}

	//------------------------------------------------------------------------------------------------
	//! The handling setting's assisted share of the full thrust ahead or astern now, m/s2, with the
	//! engine's damage. It answers the throttle at once, where the outboards' push follows the revs.
	protected float GetAssistedThrust(bool ahead)
	{
		float added = m_fAddedAstern;
		if (ahead)
			added = m_fAddedAhead;

		float efficiency = 1;
		if (m_Damage)
			efficiency = m_Damage.GetEngineEfficiency();

		return Math.Max((m_fHandling - 1) * 0.5, 0) * added * efficiency;
	}

	//------------------------------------------------------------------------------------------------
	//! The drag along the hull per metre the boat shows now; the deceleration in m/s2 is this times its
	//! speed squared. Measured where the boat is simulated, and held near the tune's until the boat
	//! has run fast enough for long enough to show its own.
	float GetDrag()
	{
		float blend = Math.Max((m_fHandling - 1) * 0.5, 0);
		float tune = m_fTuneDrag + blend * m_fAddedQuadraticDrag;
		if (tune <= 0)
			return 0;

		// The tune's weight is TUNE_DRAG_SECONDS at its own top speed.
		float topSquared = (m_fNativeAhead + blend * m_fAddedAhead) / tune;
		float weight = TUNE_DRAG_SECONDS * topSquared * topSquared;
		return (m_fDragFit + tune * weight) / (m_fDragWeight + weight);
	}

	//------------------------------------------------------------------------------------------------
	//! Healthy full-ahead acceleration, quadratic drag and linear drag from the authored handling tune.
	vector GetAuthoredDynamics()
	{
#ifdef WORKBENCH
		if (SCR_Global.IsEditMode() && !m_bPredictingRoute)
		{
			WorldEditor editor = Workbench.GetModule(WorldEditor);
			IEntitySource source;
			if (editor && editor.GetApi()) source = editor.GetApi().EntityToSource(GetOwner());
			for (int i = 0; source && i < source.GetComponentCount(); i++)
			{
				BaseContainer component = source.GetComponent(i);
				if (component.GetClassName() != "CBM_HelmComponent") continue;
				component.Get("m_fHandling", m_fHandling);
				component.Get("m_fAssistedAhead", m_fAssistedAhead);
				component.Get("m_fAssistedAstern", m_fAssistedAstern);
				component.Get("m_fAssistedQuadraticDrag", m_fAssistedQuadraticDrag);
				component.Get("m_fAssistedLinearDrag", m_fAssistedLinearDrag);
				component.Get("m_fAssistedSecondsToSpeed", m_fAssistedSecondsToSpeed);
				component.Get("m_fMeasuredQuadraticDrag", m_fMeasuredQuadraticDrag);
				component.Get("m_fMeasuredLinearDrag", m_fMeasuredLinearDrag);
				component.Get("m_fMeasuredTurnRadius", m_fMeasuredTurnRadius);
				component.Get("m_fAssistedTurn", m_fAssistedTurn);
				component.Get("m_fAssistedTurnScale", m_fAssistedTurnScale);
				component.Get("m_fRestYawRelief", m_fRestYawRelief);
				component.Get("m_fDriftResistance", m_fDriftResistance);
				component.Get("m_fCoastingRudder", m_fCoastingRudder);
				component.Get("m_fPropellerSpinUpSeconds", m_fPropellerSpinUpSeconds);
				component.Get("m_fPropellerSpinDownSeconds", m_fPropellerSpinDownSeconds);
				ReadNativeTune(GetOwner(), false);
				break;
			}
		}
#endif
		float blend = Math.Max((m_fHandling - 1) * 0.5, 0);
		return Vector(m_fNativeAhead + blend * m_fAddedAhead,
			m_fTuneDrag + blend * m_fAddedQuadraticDrag,
			m_fMeasuredLinearDrag + blend * m_fAddedLinearDrag);
	}

#ifdef WORKBENCH
	//! Changes to braking or yaw settings must refresh the line even when cruise speed is unchanged.
	void AddRoutePreviewInputs(array<vector> inputs)
	{
		GetAuthoredDynamics();
		inputs.Insert(Vector(m_fNativeAstern, m_fAddedAstern, m_fPreviewSideDrag));
		inputs.Insert(Vector(m_fNativeYawDamping, m_fRestYawRelief, m_fDriftResistance));
		inputs.Insert(Vector(m_fPropellerSpinUpSeconds, m_fPropellerSpinDownSeconds, m_fHandling));
		inputs.Insert(Vector(m_fPreviewRevsUp, m_fPreviewRevsDown, m_fNativeTopSpeed));
		inputs.Insert(Vector(m_fPreviewIdleRevs, m_fPreviewMaxRevs, m_fCoastingRudder));
		inputs.Insert(Vector(m_fAssistedTurn, m_fAssistedTurnScale, m_bScaledTurn));
		inputs.Insert(PreviewSteering(0, 1, true, 1));
		inputs.Insert(PreviewSteering(1, 1, false, 1));
	}
#endif

	protected float PreviewPower(float throttle)
	{
		float order = Math.AbsFloat(throttle);
		float power = order;
		if (order > 0 && m_Simulation && m_fPreviewMaxRevs > 0 && !GetOutboards().IsEmpty())
		{
			float revs = Math.Lerp(m_fPreviewIdleRevs, m_fPreviewMaxRevs, order);
			power = revs / m_fPreviewMaxRevs;
			power *= power;
		}
		return power;
	}

	void ReadRoutePropulsion(CBM_BoatRouteState state)
	{
		state.Revs = m_Simulation.EngineGetRPM();
		state.FullRevs = m_fFullRevs;
		if (state.FullRevs <= 0) state.FullRevs = m_Simulation.EngineGetRPMRedline();
		state.Spin = m_fPushSpin;
		state.Power = m_fPushShare;
		float healthy = m_fNativeAstern + Math.Max((m_fHandling - 1) * 0.5, 0) * m_fAddedAstern;
		if (healthy > 0) state.Thrust = GetFullThrust(false) / healthy;
	}

	//! Predict the same reversal interlock as PushOutboards, with an authored engine-inertia estimate.
	void AdvanceRoutePropulsion(CBM_BoatRouteState state, float throttle, float seconds)
	{
		if (!m_Simulation || GetOutboards().IsEmpty())
		{
			state.Power = throttle;
			if (Math.AbsFloat(throttle) <= NATIVE_ORDER_THRESHOLD) state.Power = 0;
			return;
		}
		if (state.FullRevs <= 0)
		{
			state.FullRevs = m_fPreviewMaxRevs;
			state.Revs = m_fPreviewIdleRevs;
		}
		float target = Math.Lerp(m_fPreviewIdleRevs, m_fPreviewMaxRevs, Math.AbsFloat(throttle));
		state.Revs += Math.Clamp(target - state.Revs, -m_fPreviewRevsDown * seconds, m_fPreviewRevsUp * seconds);
		float spin;
		if (throttle != 0 && state.FullRevs > 0) spin = Math.Clamp(state.Revs / state.FullRevs, 0, 1);
		if (throttle < 0) spin = -spin;
		if (spin * state.Spin < 0) spin = 0;
		state.Spin = CBM_PropellerComponent.CloseSpin(state.Spin, spin, seconds, m_fPropellerSpinUpSeconds, m_fPropellerSpinDownSeconds);
		state.Power = spin * Math.AbsFloat(spin);
	}

	//! Navigation and its forecast brake from explicit propulsion state, the engine's thrust share and the same authored drag.
	float GetRouteStoppingDistance(CBM_BoatRouteState state, float targetSpeed = 0)
	{
		float speed = Math.Max(state.Surge, 0);
		targetSpeed = Math.Max(targetSpeed, CBM_BoatRouteDriver.REST_SPEED);
		if (speed <= targetSpeed) return 0;
		vector dynamics = GetAuthoredPreviewDynamics(-1);
		float astern = m_fNativeAstern * state.Thrust;
		float assisted = Math.Max((m_fHandling - 1) * 0.5, 0) * m_fAddedAstern * state.Thrust;
		CBM_BoatRouteState braking = new CBM_BoatRouteState();
		braking.Revs = state.Revs;
		braking.FullRevs = state.FullRevs;
		braking.Spin = state.Spin;
		float distance;
		for (int i = 0; i < 240; i++)
		{
			AdvanceRoutePropulsion(braking, -1, 0.25);
			if (braking.Power <= -0.999) break;
			float deceleration = astern * Math.AbsFloat(braking.Power) + assisted + dynamics[1] * speed * speed + dynamics[2] * speed;
			float next = Math.Max(targetSpeed, speed - deceleration * 0.25);
			if (next <= targetSpeed && deceleration > 0) return distance + (speed * speed - next * next) / (2 * deceleration);
			distance += (speed + next) * 0.125;
			speed = next;
		}
		// Integrate v / deceleration(v); this includes linear drag at low speeds.
		float interval = (speed - targetSpeed) / 32;
		float integral;
		for (int sample = 0; sample <= 32; sample++)
		{
			float velocity = targetSpeed + interval * sample;
			float resistance = -dynamics[0] * state.Thrust + dynamics[1] * velocity * velocity + dynamics[2] * velocity;
			if (resistance <= 0) return float.MAX;
			float weight = 2;
			if (sample % 2 == 1) weight = 4;
			if (sample == 0 || sample == 32) weight = 1;
			integral += weight * velocity / resistance;
		}
		return distance + interval * integral / 3;
	}

	protected vector PreviewSteering(float speed, float power, bool pivot, float steering)
	{
		array<CBM_OutboardComponent> outboards = GetOutboards();
		vector response;
		if (outboards.IsEmpty()) return response;
		float rudder = m_fCoastingRudder * (1 - Math.AbsFloat(power));
		foreach (CBM_OutboardComponent outboard : outboards)
			response += outboard.EstimateSteering(speed, m_fNativeAhead / outboards.Count(), m_fNativeAstern / outboards.Count(), power, pivot, steering, rudder);
		return response;
	}

	//! The same authored propulsion law supplies speed planning and preview integration.
	vector GetAuthoredPreviewDynamics(float throttle, float steering = 0, float speed = 0, float power = -1)
	{
		vector dynamics = GetAuthoredDynamics();
		if (power < 0) power = PreviewPower(throttle);
		float blend = Math.Max((m_fHandling - 1) * 0.5, 0);
		dynamics[0] = m_fNativeAhead * power + blend * m_fAddedAhead * throttle;
		if (steering != 0 && throttle >= 0 && !GetOutboards().IsEmpty())
		{
			vector response = PreviewSteering(speed, power, throttle == 0, steering);
			dynamics[0] = response[0] + blend * m_fAddedAhead * throttle;
		}
		if (throttle < 0) dynamics[0] = -m_fNativeAstern * power - blend * m_fAddedAstern * Math.AbsFloat(throttle);
		return dynamics;
	}

	vector GetPreviewLateralDynamics(float speed, float throttle, float steering, float power = -1)
	{
		if (power < 0) power = PreviewPower(throttle);
		if (throttle < 0) power = -power;
		vector response = PreviewSteering(speed, power, throttle == 0, steering);
		return Vector(response[2], m_fPreviewSideDrag, m_fDriftResistance * Math.AbsFloat(speed));
	}

	protected float PreviewYawKept(float speed, float yaw, float hullLength = -1)
	{
		if (m_fRestYawRelief <= 0 || m_fNativeTopSpeed <= 0) return 1;
		if (hullLength < 0)
		{
			vector mins, maxs;
			GetOwner().GetBounds(mins, maxs);
			hullLength = maxs[2] - mins[2];
		}
		float ends = yaw * hullLength * 0.5;
		return Math.Clamp(Math.Sqrt(speed * speed + ends * ends) / m_fNativeTopSpeed, 1 - m_fRestYawRelief, 1);
	}

	float GetPreviewDriftAngle(float speed, float yaw, float throttle)
	{
		if (speed <= TURN_MIN_SPEED) return 0;
		float rate = GetEstimatedTurnRate(speed * 3.6, throttle);
		if (Math.AbsFloat(yaw) > rate)
		{
			throttle = 1;
			rate = GetEstimatedTurnRate(speed * 3.6, throttle);
		}
		if (rate <= 0) return 0;
		vector lateral = GetPreviewLateralDynamics(speed, throttle, Math.Clamp(yaw / rate, -1, 1));
		float acceleration = lateral[0] - yaw * speed;
		float root = Math.Sqrt(lateral[2] * lateral[2] + 4 * lateral[1] * Math.AbsFloat(acceleration));
		if (root + lateral[2] <= 0) return 0;
		float sway = 2 * acceleration / (root + lateral[2]);
		return Math.Atan2(sway, speed);
	}

	//! The steady-speed curve is corrected for the thrust actually available while accelerating or coasting.
	float GetEstimatedTurnRate(float speedKmh, float throttle, float steering = 1, float surge = float.MAX, float power = -1)
	{
		float speed = Math.Max(0, speedKmh / 3.6);
		if (surge == float.MAX) surge = speed;
		if (power < 0) power = PreviewPower(throttle);
		float referenceSpeed = Math.Max(speed, TURN_MIN_SPEED);
		float radius = m_fMeasuredTurnRadius;
		if (m_TurnRadiusBySpeed && !m_TurnRadiusBySpeed.IsEmpty()) radius = m_TurnRadiusBySpeed.Compute(referenceSpeed * 3.6);
		if (radius <= 0) return 0;
		if (GetOutboards().IsEmpty() || m_fNativeAhead <= 0) return steering * speed / Math.Max(GetAuthoredTurnRadius(speedKmh), 1);
		float hullLength;
		if (m_fRestYawRelief > 0 && m_fNativeTopSpeed > 0)
		{
			vector mins, maxs;
			GetOwner().GetBounds(mins, maxs);
			hullLength = maxs[2] - mins[2];
		}
		float steadyPower = Math.Clamp((m_fTuneDrag * referenceSpeed * referenceSpeed + m_fMeasuredLinearDrag * referenceSpeed) / m_fNativeAhead, 0, 1);
		// A flat seed from the measured full-ahead circle has one reference operating point.
		bool measuredCircle = m_fMeasuredTurnRadius > 0;
		if (m_TurnRadiusBySpeed && !m_TurnRadiusBySpeed.IsEmpty())
			measuredCircle = measuredCircle && m_TurnRadiusBySpeed.Compute(0) == m_TurnRadiusBySpeed.Compute(m_fNativeTopSpeed * 3.6);
		if (measuredCircle)
		{
			vector full = PreviewSteering(0, 1, false, 1);
			float ahead = full[0];
			float drag = m_fTuneDrag;
			if (m_fDriftResistance > 0)
			{
				ahead += full[2] / (radius * m_fDriftResistance);
				drag += 1 / (radius * radius * m_fDriftResistance);
			}
			referenceSpeed = TopSpeed(Math.Max(ahead, 0), drag, m_fMeasuredLinearDrag);
			steadyPower = 1;
		}
		vector referenceMoment = PreviewSteering(referenceSpeed, steadyPower, false, 1);
		// An astern push turns the hull against the water on the rudders; the estimate may change sign.
		float push = power;
		if (throttle < 0) push = -power;
		vector actual = PreviewSteering(surge, push, throttle == 0, steering);
		float referenceYaw = referenceSpeed / radius;
		float drive;
		if (referenceMoment[1] > 0) drive = referenceYaw * PreviewYawKept(referenceSpeed, referenceYaw, hullLength) * actual[1] / referenceMoment[1];
		float blend = Math.Max((m_fHandling - 1) * 0.5, 0);
		if (!m_bScaledTurn && m_fNativeYawDamping > 0) drive += blend * m_fAssistedTurn * steering * surge / m_fNativeYawDamping;
		float sign = 1;
		if (drive < 0) sign = -1;
		drive = Math.AbsFloat(drive);
		float low;
		float high = drive / Math.Max(1 - m_fRestYawRelief, 0.01);
		for (int i = 0; i < 20; i++)
		{
			float middle = (low + high) * 0.5;
			if (middle * PreviewYawKept(speed, middle, hullLength) < drive) low = middle;
			else high = middle;
		}
		float rate = sign * (low + high) * 0.5;
		if (m_bScaledTurn && blend > 0 && surge > 0)
		{
			float target = steering * speed / Math.Max(GetAuthoredTurnRadius(speedKmh), 1);
			if ((target - rate) * target > 0) rate = target;
		}
		return rate;
	}

	float GetEstimatedTurnRadius(float speedKmh, float throttle)
	{
		float rate = GetEstimatedTurnRate(speedKmh, throttle);
		if (rate <= 0) return 0;
		return speedKmh / (3.6 * rate);
	}

	float GetPreviewTurnResponse(float speed, float yaw)
	{
		if (m_bScaledTurn && m_fHandling > 1) return TURN_IN_SECONDS;
		return 1 / Math.Max(0.01, m_fNativeYawDamping * PreviewYawKept(speed, yaw));
	}

	float GetAuthoredSpeed(float throttle)
	{
		vector dynamics = GetAuthoredPreviewDynamics(throttle);
		return TopSpeed(Math.Max(dynamics[0], 0), dynamics[1], dynamics[2]);
	}

	//! Healthy top speed from the authored handling tune, available in Workbench without simulation.
	float GetAuthoredTopSpeed()
	{
		vector dynamics = GetAuthoredDynamics();
		return TopSpeed(dynamics[0], dynamics[1], dynamics[2]);
	}

	//! Full-steering estimate shared by navigation and the editor; the vessel owns the native curve.
	float GetAuthoredTurnRadius(float speedKmh)
	{
#ifdef WORKBENCH
		if (SCR_Global.IsEditMode()) GetAuthoredDynamics();
#endif
		float radius = m_fMeasuredTurnRadius;
		if (m_TurnRadiusBySpeed && !m_TurnRadiusBySpeed.IsEmpty())
			radius = m_TurnRadiusBySpeed.Compute(Math.Max(speedKmh, 0));
		if (radius <= 0) return 0;
		float blend = Math.Max((m_fHandling - 1) * 0.5, 0);
		if (m_bScaledTurn) return radius / (1 + blend * (m_fAssistedTurnScale - 1));
		// Added yaw acceleration gives this steady curvature against the authored yaw damping.
		if (m_fAssistedTurn > 0 && m_fNativeYawDamping > 0)
			return 1 / (1 / radius + blend * m_fAssistedTurn / m_fNativeYawDamping);
		return radius;
	}

	//! Live top speed, including engine damage and measured hull drag.
	float GetTopSpeed()
	{
		float drag = GetDrag();
		if (drag <= 0)
			return 0;

		return Math.Sqrt(GetFullThrust(true) / drag);
	}

	//------------------------------------------------------------------------------------------------
	//! Metres the boat runs from a speed along its hull, m/s, to rest at full astern, slowed by the drag
	//! the boat shows and its thrust astern, with the engine's damage. The outboards push nothing while
	//! the propeller runs down to turn astern, then by the square of the engine's share of its full
	//! revs, as the revs climb at the rate they climbed in gear at full throttle; with no climb
	//! measured yet they push in full once the propeller has run down. The handling setting's assisted
	//! share pushes from the order on. With no thrust astern the boat coasts down to STOP_SPEED.
	float GetStoppingDistance(float speed, float targetSpeed = 0)
	{
		float drag = GetDrag();
		if (speed <= targetSpeed || drag <= 0)
			return 0;

		float wait = Math.Max(m_fPushSpin, 0) * m_fPropellerSpinDownSeconds;
		float astern = GetFullThrust(false);
		if (astern <= 0)
		{
			float coasted = Math.Log(1 + drag * speed * wait) / drag;
			speed /= 1 + drag * speed * wait;
			return coasted + Math.Log(Math.Max(speed / Math.Max(targetSpeed, STOP_SPEED), 1)) / drag;
		}

		float assisted = GetAssistedThrust(false);
		float revs = m_fFullRevs;
		float climb;
		if (m_fClimbSeconds > 0)
			climb = m_fClimbRevs / m_fClimbSeconds;
		float build;
		if (climb > 0)
		{
			revs = Math.Min(m_Simulation.EngineGetRPM(), m_fFullRevs);
			build = (m_fFullRevs - revs) / climb;
		}

		// Step through the propeller's run-down and the push's build until the push is full.
		float longest = Math.Max(STOP_STEP_SECONDS, Math.Max(wait, build) / STOP_STEPS);
		float run;
		float seconds;
		while (seconds < wait || revs < m_fFullRevs)
		{
			float push = assisted;
			float step = longest;
			if (seconds < wait)
			{
				step = Math.Min(step, wait - seconds);
			}
			else
			{
				float share = revs / m_fFullRevs;
				push += (astern - assisted) * share * share;
			}

			float deceleration = drag * speed * speed + push;
			float slowed = speed - deceleration * step;
			if (slowed <= targetSpeed)
				return run + (speed * speed - targetSpeed * targetSpeed) / (2 * deceleration);

			run += (speed + slowed) * 0.5 * step;
			speed = slowed;
			revs = Math.Min(revs + climb * step, m_fFullRevs);
			seconds += step;
		}

		return run + Math.Log((astern + drag * speed * speed) / (astern + drag * targetSpeed * targetSpeed)) / (2 * drag);
	}

	//------------------------------------------------------------------------------------------------
	//! The radius of the track full rudder gives now, metres, at the boat's speed and its last push
	//! ahead; 0 until the boat has turned enough to measure it, and TURN_MAX_RADIUS where it finds no
	//! turn at that push. Pods that pivot the boat turn it at rest, below TURN_MIN_SPEED, where this
	//! is not measured; see CanPivot.
	float GetTurnRadius()
	{
		if (!m_bTurnMeasured)
			return 0;

		bool pushTold;
		return 1 / Math.Max(TurnCurvature(m_fPushNow, pushTold), 1 / TURN_MAX_RADIUS);
	}

	//------------------------------------------------------------------------------------------------
	//! The radius of the track full rudder gives at a push share, from 0 to 1 of the full thrust ahead,
	//! metres; 0 until the boat has turned at pushes spread widely enough to tell the push's effect.
	//! A boat that steers by its push, as an outboard or a pod does, turns tighter with more push; a
	//! rudder's turn is much the same at any push.
	float GetTurnRadiusAt(float push)
	{
		bool pushTold;
		float curvature = TurnCurvature(push, pushTold);
		if (!pushTold)
			return 0;

		return 1 / Math.Max(curvature, 1 / TURN_MAX_RADIUS);
	}

	//------------------------------------------------------------------------------------------------
	//! The push share, from 0 to 1 of the full thrust ahead, at which full rudder turns the boat on a
	//! track of a curvature, 1/m; -1 until the push's effect on the turn is told apart, or where more
	//! push does not tighten the turn.
	float GetPushForCurvature(float curvature)
	{
		bool pushTold;
		float atRest = TurnCurvature(0, pushTold);
		float atFull = TurnCurvature(1, pushTold);
		if (!pushTold || atFull <= atRest)
			return -1;

		return Math.Clamp((curvature - atRest) / (atFull - atRest), 0, 1);
	}

	//------------------------------------------------------------------------------------------------
	//! The track's curvature at full rudder at a push share, 1/m, from the fit of the curvature per
	//! unit of rudder as a line in the push; its slope counts once the pushes measured spread over
	//! TURN_PUSH_SPREAD, and before that the curvature is their average. 0 until measured.
	protected float TurnCurvature(float push, out bool pushTold)
	{
		pushTold = false;
		if (!m_bTurnMeasured)
			return 0;

		float meanPush = m_fTurnPSS / m_fTurnSS;
		float meanCurvature = m_fTurnKS / m_fTurnSS;
		float variance = m_fTurnPPSS / m_fTurnSS - meanPush * meanPush;
		if (variance < TURN_PUSH_SPREAD * TURN_PUSH_SPREAD)
			return meanCurvature;

		pushTold = true;
		float slope = (m_fTurnKPS / m_fTurnSS - meanPush * meanCurvature) / variance;
		return meanCurvature + slope * (push - meanPush);
	}

	//------------------------------------------------------------------------------------------------
	//! Whether pods pivot the boat in place, with the engine running and no power ordered: a pair of
	//! them either side of the centre line with a pivot share.
	bool CanPivot()
	{
		foreach (CBM_OutboardComponent outboard : GetOutboards())
		{
			CBM_PodComponent pod = CBM_PodComponent.Cast(outboard);
			if (pod && pod.Pivots())
				return true;
		}

		return false;
	}
}

//! A character a boat carries: to its deck link, and then through the handover to a player.
class CBM_Boarding
{
	ChimeraCharacter m_Character;
	//! Where the character was put, in the boat's own space.
	vector m_vPlace;
	//! World time in milliseconds at which the boat stops carrying the character to the deck link.
	float m_fCarryEnd;
	//! World time in milliseconds at which the boat gives the character up.
	float m_fEnd;
	//! Whether the deck link has held the character long enough: the boat then only keeps the place.
	bool m_bSettled;
	//! World time in milliseconds at which the deck link took the character; 0 while it has not.
	float m_fLinked;
	//! Whether the boat has put the character back on their place since the deck link took them.
	bool m_bPutBack;
	//! Whether the server has given the character over to a player.
	bool m_bHandedOver;
	bool m_bSeatExit;
	bool m_bAwaitingExit;

	//------------------------------------------------------------------------------------------------
	//! Whether the deck link has the character.
	bool IsLinked()
	{
		CharacterAnimationComponent animation = m_Character.GetAnimationComponent();
		return animation && animation.PhysicsIsLinked();
	}

	//------------------------------------------------------------------------------------------------
	//! Whether the boat has done with the character: they are down or gone, or the time is up.
	bool IsGone(float now)
	{
		if (!m_Character || now >= m_fEnd)
			return true;
		// Seat transfers can attach to another point without a native deck link.
		// Only retain a parent while the original compartment exit is still pending.
		if (m_Character.GetParent())
		{
			CompartmentAccessComponent access = m_Character.GetCompartmentAccessComponent();
			if (!m_bAwaitingExit || !access || (!access.IsInCompartment() && !access.IsGettingOut()))
				return true;
		}
		if (m_bSeatExit && IsLinked())
			return true;

		CharacterControllerComponent controller = m_Character.GetCharacterController();
		CharacterAnimationComponent animation = m_Character.GetAnimationComponent();
		return !controller || controller.GetLifeState() != ECharacterLifeState.ALIVE || (animation && animation.IsRagdollActive());
	}

	//------------------------------------------------------------------------------------------------
	//! Notes the deck link taking or losing the character, and says whether the boat still has
	//! them in hand: until the link has held them for settle milliseconds, and again once they
	//! are given over.
	bool Advance(float now, float settle)
	{
		if (IsGone(now))
			return false;

		if (m_bHandedOver)
			return true;

		if (m_bSettled || now >= m_fCarryEnd)
			return false;

		if (!IsLinked())
		{
			m_fLinked = 0;
			m_bPutBack = false;
			return true;
		}

		if (m_fLinked == 0)
			m_fLinked = now;

		m_bSettled = now - m_fLinked >= settle;
		return !m_bSettled;
	}
}

//! A door the boat has aimed at clear deck for a character leaving a seat.
class CBM_SeatExit
{
	//! The place the engine puts the character at, and the entity it belongs to.
	PointInfo m_Point;
	IEntity m_Owner;
	//! The place as the door authors it, in that entity's own space.
	vector m_vAuthored[4];
	//! Where the character is to stand, in the boat's own space.
	vector m_vPlace;
	//! World time in milliseconds at which the boat puts the door's place back.
	float m_fEnd;
}

//! The captain's get-in action. It is hidden while the boat's helm is closed to players.
class CBM_HelmGetInUserAction : SCR_GetInUserAction
{
	//------------------------------------------------------------------------------------------------
	override bool CanBeShownScript(IEntity user)
	{
		CBM_HelmComponent helm = CBM_HelmComponent.Find(GetOwner());
		return (!helm || helm.IsPlayerHelmEnabled()) && super.CanBeShownScript(user);
	}

	//------------------------------------------------------------------------------------------------
	override bool CanBePerformedScript(IEntity user)
	{
		CBM_HelmComponent helm = CBM_HelmComponent.Find(GetOwner());
		return (!helm || helm.IsPlayerHelmEnabled()) && super.CanBePerformedScript(user);
	}
}

//! Keeps AI from piloting a boat whose helm is closed to players. AI vehicle selection reads
//! CanBePiloted, which damage and repair never reset.
modded class SCR_AIVehicleUsageComponent
{
	//------------------------------------------------------------------------------------------------
	override bool CanBePiloted()
	{
		CBM_HelmComponent helm = CBM_HelmComponent.Cast(GetOwner().FindComponent(CBM_HelmComponent));
		return (!helm || helm.IsPlayerHelmEnabled()) && super.CanBePiloted();
	}
}

//! Puts the crew of a destroyed boat out through its doors first, so the vanilla hull destruction,
//! which ejects every occupant where they sit, finds the seats empty. A seat can lie inside hollow
//! collision, as the HMAS Adelaide's captain's seat lies in a bridge island with no floors, and an
//! occupant put out there falls through the island and the hull and dies.
modded class SCR_DestructibleHitzone
{
	//------------------------------------------------------------------------------------------------
	override void StartDestruction(bool immediate = false)
	{
		if (m_CompartmentManager && GetHitZoneGroup() == EVehicleHitZoneGroup.HULL && CBM_HelmComponent.Find(m_CompartmentManager.GetOwner()))
		{
			bool allEjectedImmediately;
			m_CompartmentManager.EjectRandomOccupants(1, true, allEjectedImmediately);
		}

		super.StartDestruction(immediate);
	}
}

//! Lets a boat's crew jump out of a seat under way through the engine's own exit. The engine sends
//! anyone leaving a vehicle faster than their character's VehicleRagdollSpeed into ragdoll where
//! they sit, judged by the vehicle's speed over the world. A boat's door lets out onto its own
//! deck, which moves with the seat, and a seat can lie inside hollow collision: a captain who
//! jumped out of the HMAS Adelaide's bridge under way fell through the island and the hull and
//! died. The engine judges that speed as the exit is ordered, so the boat reads as still for the
//! order alone. No physics step falls inside the order, and the boat moves on unchanged. The
//! engine then makes its usual exit: it holds the character at the seat, where the deck link
//! takes them, and puts them down at the door's place in the boat's own space. The order is
//! given on the machine that controls the character, a player's own for a player.
modded class SCR_JumpOutAction
{
	//------------------------------------------------------------------------------------------------
	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(pUserEntity);
		BaseCompartmentSlot slot = GetCompartmentSlot();
		Physics boatPhysics;
		if (character && slot && CBM_HelmComponent.Find(slot.GetOwner()))
			boatPhysics = slot.GetOwner().GetRootParent().GetPhysics();

		CharacterControllerComponent controller;
		vector velocity;
		if (boatPhysics)
		{
			controller = character.GetCharacterController();
			velocity = boatPhysics.GetVelocity();
		}

		if (!controller || velocity.LengthSq() <= controller.GetVehicleRagdollSpeedMsSq())
		{
			super.PerformAction(pOwnerEntity, pUserEntity);
			return;
		}

		boatPhysics.SetVelocity(vector.Zero);
		super.PerformAction(pOwnerEntity, pUserEntity);
		boatPhysics.SetVelocity(velocity);
	}
}

//! Whoever leaves a seat of a boat is put down on clear deck. As a character leaves a seat, on
//! the machine that controls them and on the server, which puts its own copy of a player's
//! character down, the boat aims the seat's doors, before the engine puts the character down. A
//! character who only changes seats is put down nowhere.
modded class SCR_CompartmentAccessComponent
{
	//! Integrations can identify transfers that release a native compartment for another seat.
	protected bool CBM_IsInternalSeatTransfer(IEntity vehicle)
	{
		return false;
	}

	//------------------------------------------------------------------------------------------------
	override protected void OnCompartmentLeft(IEntity targetEntity, BaseCompartmentManagerComponent manager, int mgrID, int slotID, bool move)
	{
		CBM_HelmComponent helm;
		if (manager && !move && !CBM_IsInternalSeatTransfer(manager.GetOwner()))
			helm = CBM_HelmComponent.Find(manager.GetOwner());

		BaseCompartmentSlot slot;
		if (helm)
			slot = manager.FindCompartment(slotID, mgrID);

		RplComponent rpl = RplComponent.Cast(GetOwner().FindComponent(RplComponent));
		if (slot && (!rpl || rpl.IsOwner() || rpl.Role() == RplRole.Authority))
			helm.AimSeatExit(GetOwner(), slot);

		super.OnCompartmentLeft(targetEntity, manager, mgrID, slotID, move);
	}
}

//! A character who stands on a boat takes no collision damage from that boat. Vanilla spares a
//! character who walks into a still wall and hurts them only when the other body's momentum, its
//! world speed times its mass, carries it into them. Every bench and wall of a moving boat carries
//! the whole boat's momentum, so a crewman who stepped against a bench while the boat turned was
//! knocked out. A character the boat still carries to its deck link, or through the handover to a
//! player, is spared the same way. So is a ragdoll that lies on a flight deck, by that deck's
//! boat: `CBM_DeckRagdoll` links it there. Any other ragdoll keeps the vanilla rule, as
//! does a character hit by any other vehicle. A vehicle or cargo on the boat's deck is judged by
//! the vanilla rule from its own motion against the deck, which also sets the damage: the
//! contact's closing speed counts the shove a moving part gives the character it sweeps, and on a
//! client a standing character's velocity lacks the boat's turn. A character over the deck whom
//! the link has not taken yet, one just spawned there or moved there by Game Master, is spared as
//! well: until it does they stand still in the world while the boat sweeps past them.
//!
//! A character who lands on a boat is hurt by how fast they met its deck. The engine judges a
//! landing by the character's speed over the world, which on a boat holds the boat's own: a
//! swimmer Game Master put on a deck making 11 m/s died of the fall on arriving. It judges a
//! ragdoll's fall the same way; on a flight deck the ragdoll's hips against the deck are judged.
modded class SCR_CharacterDamageManagerComponent
{
	//! Vanilla lets a contact hurt a character above this closing speed, in m/s.
	protected static const float CBM_HURT_CLOSING = 3;
	//! How often a ragdoll with no flight deck under it looks for one as it touches things, ms.
	protected static const float CBM_DECK_LOOK_MS = 500;
	protected ref CBM_DeckRagdoll m_CBMRagdoll;
	protected float m_fCBMNextDeckLook;

	//------------------------------------------------------------------------------------------------
	override void OnLifeStateChanged(ECharacterLifeState previousLifeState, ECharacterLifeState newLifeState, bool isJIP)
	{
		super.OnLifeStateChanged(previousLifeState, newLifeState, isJIP);
		// Their ragdoll starts at rest in the world, and in the air where what they stood on does
		// not hold a ragdoll: its deck link cannot wait for a contact.
		ChimeraCharacter character = ChimeraCharacter.Cast(GetOwner());
		if (character && newLifeState != ECharacterLifeState.ALIVE)
			m_CBMRagdoll = CBM_DeckRagdoll.Link(m_CBMRagdoll, character);
	}

	//------------------------------------------------------------------------------------------------
	//! A ragdoll with no deck link gets one as it touches anything over a flight deck: a
	//! knocked-down character's, or a body's that lands there.
	protected void CBM_LinkRagdoll(IEntity owner)
	{
		if (m_CBMRagdoll && m_CBMRagdoll.GetShip())
			return;
		ChimeraCharacter character = ChimeraCharacter.Cast(owner);
		float now = owner.GetWorld().GetWorldTime();
		if (!character || now < m_fCBMNextDeckLook || !character.GetAnimationComponent().IsRagdollActive())
			return;
		m_fCBMNextDeckLook = now + CBM_DECK_LOOK_MS;
		m_CBMRagdoll = CBM_DeckRagdoll.Link(m_CBMRagdoll, character);
	}

	//------------------------------------------------------------------------------------------------
	override void OnHandleFallDamage(EFallDamageType fallDamageType, vector velocityVector)
	{
		IEntity boat;
		if (fallDamageType == EFallDamageType.LANDING)
			boat = CBM_HelmComponent.BoatUnder(GetOwner());
		if (boat && boat.GetPhysics())
		{
			vector up = boat.GetTransformAxis(1);
			velocityVector = up * vector.Dot(velocityVector - boat.GetPhysics().GetVelocityAt(GetOwner().GetOrigin()), up);
		}
		else if (fallDamageType == EFallDamageType.RAGDOLL && m_CBMRagdoll)
		{
			velocityVector = m_CBMRagdoll.FallVelocity(velocityVector);
		}

		super.OnHandleFallDamage(fallDamageType, velocityVector);
	}

	//------------------------------------------------------------------------------------------------
	override bool FilterContact(IEntity owner, IEntity other, Contact contact)
	{
		CBM_LinkRagdoll(owner);
		if (CBM_IsAboard(owner, other))
			return false;

		float momentum;
		float closing = CBM_DeckClosing(owner, other, contact, momentum);
		if (closing >= 0 && (momentum < MIN_OTHER_MOMENTUM || (closing <= CBM_HURT_CLOSING && !IsFallingVehicle(owner, other, contact))))
			return false;

		return super.FilterContact(owner, other, contact);
	}

	//------------------------------------------------------------------------------------------------
	override protected void OnFilteredContact(IEntity owner, IEntity other, Contact contact)
	{
		float momentum;
		float closing = CBM_DeckClosing(owner, other, contact, momentum);
		if (closing >= 0 && !IsFallingVehicle(owner, other, contact))
			CalculateCollisionDamage(owner, other, contact.Position, closing);
		else
			super.OnFilteredContact(owner, other, contact);
	}

	//------------------------------------------------------------------------------------------------
	//! A deck body's closing speed and momentum against its deck; -1 unless owner is aboard its boat.
	protected float CBM_DeckClosing(IEntity owner, IEntity other, Contact contact, out float momentum)
	{
		IEntity body;
		if (other)
			body = other.GetRootParent();
		CBM_FlightDeckComponent deck = CBM_FlightDeckComponent.DeckOf(body);
		if (!deck || !CBM_IsAboard(owner, deck.GetOwner()))
			return -1;

		Physics physics = body.GetPhysics();
		vector moving = physics.GetVelocityAt(contact.Position) - deck.DeckVelocityAt(contact.Position);
		momentum = moving.Length() * physics.GetMass();
		return Math.AbsFloat(vector.Dot(moving, contact.Normal));
	}

	//------------------------------------------------------------------------------------------------
	//! Whether owner stands linked to the boat other belongs to, that boat still carries them to
	//! its deck link, or they are over its deck on their feet without that link: not linked yet, or
	//! linked to a vehicle that stands there. The engine can be linked without naming the entity;
	//! owner is then taken to stand on that boat. A ragdoll is aboard the boat whose flight deck it
	//! is linked to.
	protected bool CBM_IsAboard(IEntity owner, IEntity other)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(owner);
		CBM_HelmComponent helm;
		if (character && other)
			helm = CBM_HelmComponent.Find(other);

		if (!helm)
			return false;

		CharacterAnimationComponent animation = character.GetAnimationComponent();
		if (animation && animation.IsRagdollActive() && m_CBMRagdoll && m_CBMRagdoll.GetShip())
			return m_CBMRagdoll.GetShip() == helm.GetOwner();
		if (animation && animation.PhysicsIsLinked())
		{
			IEntity linked = animation.GetLinkedEntity();
			if (!linked || linked.GetRootParent() == other.GetRootParent())
				return true;
		}
		else if (helm.IsBoarding(character))
		{
			return true;
		}

		return animation && !animation.IsRagdollActive() && CBM_HelmComponent.BoatUnder(character) == helm.GetOwner();
	}
}

// All VoroDeploy consumers share CBM's deck linking and ownership handover.
modded class VDEP_SpawnSurface
{
	override void InheritVelocity(IEntity body)
	{
		super.InheritVelocity(body);
		ChimeraCharacter character = ChimeraCharacter.Cast(body);
		CBM_HelmComponent helm = CBM_HelmComponent.Find(m_Vehicle);
		if (character && helm)
			helm.Board(character);
	}

	override bool IsReadyForPossession(IEntity body)
	{
		CBM_HelmComponent helm = CBM_HelmComponent.Find(m_Vehicle);
		return super.IsReadyForPossession(body) && (!helm || !helm.IsBoarding(body));
	}

	override void OnPossessed(IEntity body)
	{
		super.OnPossessed(body);
		ChimeraCharacter character = ChimeraCharacter.Cast(body);
		CBM_HelmComponent helm = CBM_HelmComponent.Find(m_Vehicle);
		if (character && helm)
			helm.HandOver(character);
	}
}

//! A boat's captain sees no handbrake or turbo control hints. The attributes are the base class's: without
//! them on the modded class the config loader no longer knows the class, and every control hint of
//! the game is lost. The captain sees no door hints either: the helm door is a real compartment
//! door, so that ejection puts the captain out at its exit, but it has nothing to open or close.
[BaseContainerProps(), SCR_AvailableActionContextTitle()]
modded class SCR_AvailableActionContext
{
	//------------------------------------------------------------------------------------------------
	override bool IsAvailable(notnull SCR_AvailableActionsConditionData data, float timeSlice)
	{
		if (m_sAction == "CarHandBrake" || m_sAction == "CarHandBrakePersistent"
			|| m_sAction == "CarTurbo" || m_sAction == "CarTurboToggle" || m_sAction == "VehicleDoorToggle")
		{
			IEntity vehicle = data.GetCurrentVehicle();
			if (vehicle && vehicle.FindComponent(CBM_HelmComponent))
				return false;
		}

		return super.IsAvailable(data, timeSlice);
	}
}
