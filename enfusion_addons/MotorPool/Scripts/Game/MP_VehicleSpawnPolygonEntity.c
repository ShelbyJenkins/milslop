[EntityEditorProps(category: "GameScripted/MotorPool/Authoring", description: "Closed vehicle spawn polygon. Edit its points and search settings here; the parent selects the vehicle and heading.", color: "255 140 0 255")]
class MP_VehicleSpawnPolygonEntityClass : PolylineShapeEntityClass {}

class MP_VehicleSpawnPolygonEntity : PolylineShapeEntity
{
	[Attribute("0", UIWidgets.EditBox, "Desired vehicle count for the capacity preview. This is an authoring guide; every runtime batch must find enough space again.", "0 128 1", category: "MotorPool/Polygon")]
	int m_iPreviewTarget;

	[Attribute("128", UIWidgets.EditBox, "Maximum vehicles shown in the estimated capacity preview. This does not limit runtime batches, which may request up to 128 vehicles.", "1 128 1", category: "MotorPool/Polygon")]
	int m_iMaximumVehicles;

	[Attribute("10", UIWidgets.EditBox, "Preferred clear metres between vehicle boxes, with half that margin at the outline. Searches reduce this gap when the requested count will not fit; vehicle clearance remains required. Vehicles share the parent's heading but are not arranged in rows.", "0 50 0.1", category: "MotorPool/Polygon")]
	float m_fVehicleGap;

	[Attribute("4096", UIWidgets.EditBox, "Candidate positions searched per request and preview. More samples can find additional spaces in difficult areas. A failed search means this attempt could not fit the batch, not that no possible arrangement exists.", "128 16384 128", category: "MotorPool/Polygon")]
	int m_iSearchSamples;

	[Attribute("50", UIWidgets.EditBox, "Maximum milliseconds spent searching per runtime batch or preview. A time or sample limit may underestimate capacity; increase only when a difficult area needs a longer search.", "1 1000 1", category: "MotorPool/Polygon")]
	int m_iSearchBudgetMs;

	bool HasValidSettings()
	{
		return m_iMaximumVehicles >= 1 && m_iMaximumVehicles <= 128
			&& m_iPreviewTarget >= 0 && m_iPreviewTarget <= 128
			&& m_iSearchBudgetMs >= 1 && m_iSearchBudgetMs <= 1000
			&& m_iSearchSamples >= 128 && m_iSearchSamples <= 16384 && m_fVehicleGap >= 0;
	}

	float GetGroundTolerance() { return 0.35; }
}

[EntityEditorProps(category: "GameScripted/MotorPool/Authoring", description: "Closed ground vehicle spawn polygon with search, spacing, capacity and ground-tolerance settings.", color: "255 140 0 255")]
class MP_GroundSpawnPolygonEntityClass : MP_VehicleSpawnPolygonEntityClass {}

class MP_GroundSpawnPolygonEntity : MP_VehicleSpawnPolygonEntity
{
	[Attribute("0.35", UIWidgets.EditBox, "Maximum ground height departure in metres from the vehicle's support plane, sampled across its footprint. Rejects humps and dips that a centre-only check misses.", "0.05 0.5 0.05", category: "MotorPool/Polygon")]
	protected float m_fGroundTolerance;

	override bool HasValidSettings()
	{
		return super.HasValidSettings() && m_fGroundTolerance >= 0.05 && m_fGroundTolerance <= 0.5;
	}

	override float GetGroundTolerance() { return m_fGroundTolerance; }
}
