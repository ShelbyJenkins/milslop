class EWC_WorldQueryRadiusRequest : JsonApiStruct
{
	ref array<float> center;
	float radius;
	int limit;
	string scope;
	string className;
	bool requireObject;

	void EWC_WorldQueryRadiusRequest()
	{
		RegV("center");
		RegV("radius");
		RegV("limit");
		RegV("scope");
		RegV("className");
		RegV("requireObject");
	}
}

class EWC_WorldQueryRadiusResponse : EWC_WorldEditResponse
{
	int totalCount;
	int withoutEditorId;
	ref array<ref EWC_ListedEntity> entities = {};

	void EWC_WorldQueryRadiusResponse()
	{
		RegV("totalCount");
		RegV("withoutEditorId");
		RegV("entities");
	}
}

class EWC_WorldQueryRadius : EWC_WorldRead
{
	protected WorldEditorAPI m_Api;
	protected ref EWC_WorldQueryRadiusRequest m_Request;
	protected ref EWC_WorldQueryRadiusResponse m_Response;

	override JsonApiStruct GetRequest()
	{
		return new EWC_WorldQueryRadiusRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		m_Request = EWC_WorldQueryRadiusRequest.Cast(request);
		m_Response = new EWC_WorldQueryRadiusResponse();
		m_Api = ReadApiOutsidePlay(m_Response);
		if (!m_Api)
			return m_Response;
		EQueryEntitiesFlags flags = EQueryEntitiesFlags.ALL;
		if (m_Request.scope == "static")
			flags = EQueryEntitiesFlags.STATIC;
		else if (m_Request.scope == "dynamic")
			flags = EQueryEntitiesFlags.DYNAMIC;
		if (m_Request.requireObject)
			flags |= EQueryEntitiesFlags.WITH_OBJECT;
		vector center = Vector(m_Request.center[0], m_Request.center[1], m_Request.center[2]);
		if (!m_Api.GetWorld().QueryEntitiesBySphere(center, m_Request.radius, Collect, null, flags))
			m_Response.Refuse("query-cancelled", "The World did not finish the radius query");
		else
			m_Response.status = "ok";
		return m_Response;
	}

	protected bool Collect(IEntity entity)
	{
		IEntitySource source = m_Api.EntityToSource(entity);
		string className = entity.Type().ToString();
		if (source)
			className = source.GetClassName();
		if (!m_Request.className.IsEmpty() && !className.Contains(m_Request.className))
			return true;
		m_Response.totalCount++;
		if (!source)
		{
			m_Response.withoutEditorId++;
			return true;
		}
		if (m_Response.entities.Count() < m_Request.limit)
			m_Response.entities.Insert(EWC_ListedEntity.FromSource(source, entity.GetOrigin()));
		return true;
	}
}
