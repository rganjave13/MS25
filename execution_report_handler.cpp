#include "execution_report_handler.h"
#include "db_visit.h"
#include "trade_calculation.h"
#include "msg_header_express.h"
#include "msg_rcd_comparer.h"
#include "rms_imdb_mgr.h"
#include "rms_mgr_ref.h"

using namespace mercury::net::messages;

/**
 * \brief Try to parse the given ExecutionReport message.
 *
 * \param param a BuffRecvParam object which contains the received message.
 * \param report a ExecutionReport object to store the parsed result.
 * \param result a RMSErrCode object to store the result of parsing.
 * \param error_msg a string to store the error message.
 *
 * \return true if the parsing is successful, false otherwise.
 */
bool ExecutionReport_Handler::ParseMsg(const BuffRecvParam &param, ExecutionReport &report, RMSErrCode &result, std::string &error_msg)
{
	if (param.buff == NULL || param.header.msgtype != MSG_TYPE_EXECUTION_REPORT)
	{
		return false;
	}

	if (!report.ParseFromArray(param.buff, param.length))
	{
		result = RMSLogRetError(error_msg, MSG_PARSING_FAILURE, param.header.seq, param.header.msgtype,
			param.header.sender, param.header.onbehalfof);
		return false;
	}

	if (!report.has_exectranstype())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "ExecTransType");
		return false;
	}

	LOG_TRANS(LOGGER, "%s Received ExecutionReport(%c, %c) %s<%s, %s, %s, %s, %s, %f, %f, %c, %c, %c, %f, %s>.\n",
		MsgHeaderExpress(param.header).c_str(), (char)report.exectranstype(),
		(char)report.exectype(),
		report.orderid().c_str(), report.clientid().c_str(),
		report.account().c_str(), report.product().c_str(),
		report.exchange().c_str(), report.instrument().c_str(),
		report.cumqty(), report.avgprice(), report.ordstatus(),
		report.side(), report.handlinst(), report.orderqty(), report.symbolsfx().c_str());

	return true;
}

/**
 * Prepare the database visit object before processing the Execution Report.
 * This function first validates the Execution Report message.
 * If the validation is successful, it initializes the database visit object.
 * Then it loads the current order from database and updates the order value.
 * If any of the above steps fails, it returns false and sets the result code.
 *
 * \param db_visit a DBVisit object to store the database visit information.
 *
 * \return true if the preparation is successful, false otherwise.
 */
bool ExecutionReport_Handler::Prepare(DBVisit &db_visit)
{
	if (!ValidateReport())
	{
		return false;
	}

	if (!db_visit.Init(
		report.clientid().c_str(),
		report.account().c_str(),
		report.product().c_str(),
		report.exchange().c_str(),
		report.instrument().c_str(),
		report.symbolsfx().c_str()))
	{
		result = RMSLogRetError(error_msg, ARCHIVE_NOT_FOUND, "Execution Report",
			report.orderid().c_str(), report.clientid().c_str(), report.account().c_str(),
			report.product().c_str(), report.exchange().c_str(), report.instrument().c_str());
		return false;
	}

	if (!LoadOrder(db_visit))
	{
		return false;
	}

	if (!UpdateOrderValue(db_visit))
	{
		return false;
	}

	return true;
}

/**
 * Validate the Execution Report message.
 * This function validates the Execution Report message.
 * It checks if the message contains the required fields such as Client ID, Account, and Order Time.
 * If any of the required fields are missing, it returns false and sets the result code.
 *
 * @return true if the validation is successful, false otherwise.
 */
bool ExecutionReport_Handler::ValidateReport()
{
	LOG_INFO(LOGGER, "OrderID[%s] status[%c]\n", report.orderid().c_str(), report.ordstatus());

	if (!report.has_clientid())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "Client ID");
		return false;
	}

	if (!report.has_account())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "Account");
		return false;
	}

	if (!report.has_ordertime())
	{
		result = RMSLogRetError(error_msg, MSG_FIELD_MISSING, "OrderTime");
		return false;
	}

	return true;
}

/**
 * Load the current order from the database based on the order id in the Execution Report.
 * If the order does not exist, it sets the result code and returns false.
 * @param[in] db_visit The database visit object.
 * @return true if the order is loaded successfully, false otherwise.
 */
bool ExecutionReport_Handler::LoadOrder(DBVisit &db_visit)
{
	if (db_visit.LoadCurOrder(report.orderid().c_str()) == NULL)
	{
		result = RMSLogRetError(error_msg, ORD_NOT_FOUND, report.orderid().c_str(), report.clientid().c_str(), report.account().c_str(),
			report.product().c_str(), report.exchange().c_str(), report.instrument().c_str());
		return false;
	}
	return true;
}

/**
 * Run the execution report handler.
 * @param[in] db_visit The database visit object.
 * @return true if the execution report is processed successfully, false otherwise.
 * @details This function validates the current order in the database based on the execution report.
 * 		If the validation is not successful, it returns false.
 * 		It then processes the current order in the database based on the execution report.
 * 		If the processing is not successful, it returns false.
 * 		Finally, it returns true if all the above operations are successful.
 */
bool ExecutionReport_Handler::Run(DBVisit &db_visit)
{
	if (!ValidateCurOrder(db_visit))
	{
		return false;
	}

	if (!ProcessCurOrder(db_visit))
	{
		return false;
	}

	return true;
}

/**
 * Validate the current order in the database. If the current order exists, it compares the id, client id, account, product, exchange, instrument, side, order type, order qty, and price fields.
 * If the comparison is not successful, it returns false. If the comparison is successful, it returns true without modifying anything in the database.
 * If the current order does not exist, it simply returns true.
 *
 * @param db_visit The database visit object.
 * @return true if the validation is successful, otherwise false.
 */
bool ExecutionReport_Handler::ValidateCurOrder(DBVisit &db_visit)
{
	if (!MsgRcdComparer::CompareOrderFeature(*db_visit.GetCurOrder(), report))
	{
		result = RMSLogRetError(error_msg, ORD_ID_CONFLICT, report.orderid().c_str());
		return false;
	}
	return true;
}

/**
 * @brief Run the transaction logic for an execution report.
 * @param[in] msgheader The message header for the execution report.
 * @param[in] msg The execution report message.
 * @return 0 if the transaction is successful, -1 otherwise.
 * @details This function runs the transaction logic for an execution report.
 * 		It first initializes the database visit object and sets up the error message.
 * 		Then it tries to prepare the database visit object and run the transaction.
 * 		If the transaction is successful, it sends out an update message and disposes of the database visit object.
 * 		Otherwise, it logs an error and disposes of the database visit object.
 * 		Finally, it returns 0 if the transaction is successful, -1 otherwise.
 */
int ExecutionReport_Handler::RunTransaction(const mercury::net::MessageHeader & msgheader, ExecutionReport &msg)
{
	error_msg.clear();
	result = RMS_SUCCESS;
	header = msgheader;
	report = msg;

	RMS_TRANS_BEGIN;
	DBVisit db_visit;

	try
	{
		if (Prepare(db_visit))
		{
			if (Run(db_visit))
			{
				try
				{
					SendMsgUpdate(db_visit);
				}
				catch (...) {}
				db_visit.Dispose();
				RMS_TRANS_END;
				return 0;
			}
		}
	}
	catch (...)
	{
		result = RMSLogRetError(error_msg, UNEXPECTED_EXCEPTION);
	}
	try
	{
		OnFailed(db_visit);
	}
	catch (...) {}
	db_visit.Dispose();
	RMS_TRANS_END;
	return -1;
}

/**
 * @brief Send updated account filter, instrument filter and positions to the gateway.
 *        This function sends the updated account filter, instrument filter and positions to the gateway.
 *        It takes a DBVisit object as the parameter, which contains the updated account filter, instrument filter and positions.
 *        If the update is successful, it returns true; otherwise it returns false.
 *
 * @param db_visit The DBVisit object that contains the updated account filter, instrument filter and positions.
 *
 * @return true if the update is successful, false otherwise.
 */
void ExecutionReport_Handler::SendMsgUpdate(DBVisit &db_visit)
{
	if (CFG->gateway_ids.size() == 0)
		return;

	AccountFilter *leaf_acc = db_visit.GetLeafAccFlt();
	if (leaf_acc == NULL)
		return;

	RMSRcdDistriProxy proxy(true);

	for (CAList::iterator ca_iter = db_visit.GetCAList().begin();
		ca_iter != db_visit.GetCAList().end();
		++ca_iter)
	{
		AccFlt *cur_acc_flt = (*ca_iter)->GetAccount();
		// Broadcast AccountFilter
		if ((*ca_iter)->IsAccountModified())
		{
			proxy.BroadcastAccFlt(cur_acc_flt);
		}

		// Broadcast InstrumentFilter
		if ((*ca_iter)->IsInstrumentFilterModified())
		{
			proxy.BroadcastInsFlt((*ca_iter)->GetInstrumentFilter(), cur_acc_flt);
		}
	}

	// Broadcast Positions
	if (db_visit.IsCurPosModified())
	{
		proxy.BroadcastPos(db_visit.GetCurPos());
	}
}