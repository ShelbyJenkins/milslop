/**
 * EWC_Protocol.c - Shared handler-level response fields (not a handler)
 *
 * EWC_Response is the JSON payload returned after the Workbench NET API
 * dispatcher itself has replied with status "Ok". Its lower-case status is
 * therefore an EWC handler verdict, not the outer NET API envelope status.
 */

class EWC_Response : JsonApiStruct
{
	string status;
	string code;
	string message;

	void EWC_Response()
	{
		RegV("status");
		RegV("code");
		RegV("message");
	}
}
