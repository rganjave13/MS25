#ifndef __EXECUTION_REPORT_3_4_8_c_HANDLER_H__
#define __EXECUTION_REPORT_3_4_8_c_HANDLER_H__

#include "execution_report_handler.h"

//STATUS_CANCELLED | STATUS_REJECT | STATUS_EXPIRE | STATUS_DFD
class ExecutionReport_3_4_8_C_Handler: public ExecutionReport_Handler
{
public:
	RMSErrCode PreCheck(mercury::net::messages::ExecutionReport &msg);

protected:
	virtual bool UpdateOrderValue(DBVisit &db_visit);
	virtual bool ProcessCurOrder(DBVisit &db_visit);

private:
	bool UpdateOrder(DBVisit &db_visit);
};

#endif