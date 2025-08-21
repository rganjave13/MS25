#ifndef __EXECUTION_REPORT_H_HANDLER_H__
#define __EXECUTION_REPORT_H_HANDLER_H__

#include "execution_report_handler.h"
#include "rms_rcd_distri_proxy.h"

struct Positions;
//EXEC_TYPE_TRADE_CAX
//handle trade cancel request from user
class ExecutionReport_H_Handler:public ExecutionReport_Handler
{
protected:
	virtual bool UpdateOrderValue(DBVisit &db_visit);
	virtual bool ProcessCurOrder(DBVisit &db_visit);

private:
	bool UpdateOrder(DBVisit &db_visit);

	bool DeletePos(Positions *item, RMSRcdDistriProxy broadcast);

};

#endif