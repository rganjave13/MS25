#ifndef __ORDER_CANCEL_REJECT_HANDLER_H__
#define __ORDER_CANCEL_REJECT_HANDLER_H__

#include "order_handler.h"
#include "standard_intermediate_data.h"

// mercury::net::messages::OrderCancelReject for OrderReplace issue.
class OrderCancelRejectHandler: public OrderHandler
{
protected:
	bool ParseMsg(const BuffRecvParam &param);
	bool Prepare(DBVisit &db_visit);
	bool GenerateIntermediateData(DBVisit &db_visit);
	bool Run(DBVisit &db_visit);
	
private:
	StandardIntermediateData data;
	mercury::net::messages::OrderCancelReject order;
};

#endif