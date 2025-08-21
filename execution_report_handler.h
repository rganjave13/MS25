#ifndef __EXECUTION_REPORT_HANDLER_H__
#define __EXECUTION_REPORT_HANDLER_H__

#include "standard_intermediate_data.h"
#include "message_library.h"
#include "session_manager.h"
#include "rms_error.h"

class DBVisit;

//EXEC_TYPE_TRADE_CORRECT
class ExecutionReport_Handler
{
public:
	static bool ParseMsg(const BuffRecvParam &param, mercury::net::messages::ExecutionReport &report, RMSErrCode &result, std::string &error_msg);

	int RunTransaction(const mercury::net::MessageHeader & msgheader, mercury::net::messages::ExecutionReport &msg);

protected:
	virtual void OnFailed(DBVisit &db_visit) {}

	virtual bool ValidateReport();

	virtual bool LoadOrder(DBVisit &db_visit);

	virtual bool UpdateOrderValue(DBVisit &db_visit) {return true;}

	virtual bool ValidateCurOrder(DBVisit &db_visit);

	virtual bool ProcessCurOrder(DBVisit &db_visit) { return true; }

	StandardIntermediateData data;
	RMSErrCode result;
	string error_msg;
	mercury::net::MessageHeader header;
	mercury::net::messages::ExecutionReport report;

private:
	bool Prepare(DBVisit &db_visit);
	bool Run(DBVisit &db_visit);
	void SendMsgUpdate(DBVisit &db_visit);
};

#endif