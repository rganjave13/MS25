#ifndef __ORDER_REPLACE_HANDLER_H__
#define __ORDER_REPLACE_HANDLER_H__

#include "order_handler.h"
#include "order_replace_data.h"

class OrderInfo;
struct Order;
struct Instrument;
struct CompositeAccount;
class OrderReplaceHandler: public OrderHandler
{
protected:
	bool ParseMsg(const BuffRecvParam &param);
	bool Prepare(DBVisit &db_visit);
	bool GenerateIntermediateData(DBVisit &db_visit);
	bool Run(DBVisit &db_visit);
	void OnFailed(DBVisit &db_visit);
		
private:
	void UpdateShortSellOrNewBuy();
	
	//RMSErrCode OptionConversion();
	RMSErrCode CheckUnderlyingLevel(DBVisit& db_visit);

	RMSErrCode CheckInstrumentLevel(DBVisit &db_visit);
	
	RMSErrCode CheckAccountLevel(Order &new_ord_rcd, DBVisit &db_visit);
	
	void GenerateAndSendExecutionReport();

	bool GenerateOrderCancelReject(mercury::net::messages::OrderCancelReject &order_cancel_reject);

	bool InitializeNewOrder(Order &ord_rcd, DBVisit &db_visit);
	
	OrderReplaceData data;
	mercury::net::messages::OrderReplace order;

	bool isLiquidateOrder();

	//RMSErrCode OptionValidation(DBVisit& db_visit);
};

#endif