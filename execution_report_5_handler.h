#ifndef __EXECUTION_REPORT_5_HANDLER_H__
#define __EXECUTION_REPORT_5_HANDLER_H__

#include "execution_report_handler.h"

//STATUS_REPLACED
class ExecutionReport_5_Handler :public ExecutionReport_Handler
{
protected:
	virtual bool ProcessCurOrder(DBVisit &db_visit);
	virtual bool UpdateOrderValue(DBVisit &db_visit);

private:
	bool UpdateOrder(DBVisit &db_visit);
};

#endif