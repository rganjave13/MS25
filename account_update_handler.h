#ifndef __ACCOUNT_UPDATE_HANDLER_H__
#define __ACCOUNT_UPDATE_HANDLER_H__

#include "rms_error.h"
#include "acc_upd_recalculation.h"
#include "msg_header_express.h"
#include "msg_rcd_converter.h"
#include "rms_rcd_distri_proxy.h"

using namespace mercury::net::messages;

class AccountUpdateHandler
{
public:
	typedef AccountUpdate RecvMsg;

	/**
	 * @brief Handle account update message
	 * 
	 * @param[in] header Message header
	 * @param[in] msg Account update message
	 * @param[in] broadcast Record distribution proxy
	 * 
	 * @return Success or not
	 */
	static bool Update(const MessageHeader &header, const AccountUpdate &msg, RMSRcdDistriProxy broadcast)
	{
		if(msg.items_size() == 0)
			return false;

		bool rst = true;
		for(int index = 0; index < msg.items_size(); ++index)
		{
			const AccountUpdateItem &item = msg.items(index);
			if(&item == NULL)
				continue;

			LOG_TRANS(LOGGER, "%s Received AccountUpdateItem %c <%s,%s,%s,%c,%c,%d,%f,%f,%f,%f,%c,%c>.\n", MsgHeaderExpress(header).c_str(),
				item.action(), item.clientid().c_str(), item.account().c_str(), item.trader().c_str(),item.actionmode(),item.calcmode(),item.authorizedordertype(),
				item.cashbalance(),item.depositwithdraw(), item.buylimit(),item.selllimit(),item.nettingmode(),item.newnettingmode());
			if(item.action() == ACTION_ADD)
			{
				rst &= AddAccFlt(item, broadcast);
			}
			else if(item.action() == ACTION_UPDATE)
			{
				rst &= UpdateAccFlt(item, broadcast);
			}
			else if(item.action() == ACTION_DELETE)
			{
				rst &= DeleteAccFlt(item, broadcast);
			}
		}
		return rst;
	}

private:
/**
 * @brief Add an account filter to database
 *
 * @param[in] item the account update item to be added
 * @param[in] broadcast Record distribution proxy
 *
 * @return Success or not
 *
 * @note This function will add the account filter to database if it is valid and not existed.
 * If the account filter is not valid or already existed, it will return false.
 *
 * @note This function will broadcast the added account filter to the RMS.
 */
	static bool AddAccFlt(const AccountUpdateItem &item, RMSRcdDistriProxy broadcast)
	{
		RMS_TRANS_BEGIN;

		if(AccountFilter::IsAccount(item.account().c_str()))
		{
			if(DBMGR_RMS->GetAccountFilterTable()->CheckExistence(
				item.clientid().c_str(), item.account().c_str()))
			{
				RMSLogError(ACC_FLT_ALREADY_EXISTED, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
				return false;
			}
		}
		else if(AccountFilter::IsTrader(item.account().c_str(), item.trader().c_str()))
		{
			if(DBMGR_RMS->GetAccountFilterTable()->CheckExistence(
				item.clientid().c_str(), item.account().c_str(), item.trader().c_str()))
			{
				RMSLogError(ACC_FLT_ALREADY_EXISTED, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
				return false;
			}
		}
		else if(!AccountFilter::IsFolder(item.account().c_str(), item.trader().c_str()))
		{
			RMSLogError(INVALID_ACC_FLT, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
			return false;
		}

		if(DBMGR_RMS->GetAccountFilterTable()->CheckExistence(item.path().c_str()))
		{
			RMSLogError(ACC_FLT_ALREADY_EXISTED, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
			return false;
		}

		if(IS_NULL_OR_EMPTY(item.path().c_str())) // root
		{
			if(item.parentline() > 0)
			{
				RMSLogError(INVALID_ACC_FLT, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
				return false;
			}
		}
		else
		{
			std::string parent_path;
			if(!AccountFilter::CalcParentPath(parent_path, item.path().c_str()))
			{
				RMSLogError(INVALID_ACC_FLT, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
				return false;
			}
			if(!DBMGR_RMS->GetAccountFilterTable()->CheckParent(parent_path.c_str(), 
				item.parentline()))
			{
				RMSLogError(INVALID_ACC_FLT, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
				return false;
			}
		}

		AccountFilter acc;
		if(!MsgRcdConverter::FromAccMsgToRec(acc, item, true))
		{
			RMSLogError(ACC_FLT_CREATION_FAILURE, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
			return false;
		}

		if(!DBMGR_RMS->GetInt4IDTable()->GetNewID(acc.line, LineID))
		{
			RMSLogError(ACC_FLT_CREATION_FAILURE, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
			return false;
		}

		if(!acc.IsValid())
		{
			RMSLogError(ACC_FLT_CREATION_FAILURE, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
			return false;
		}

		acc.UpdateHashKeys();
		if(!DBMGR_RMS->GetAccountFilterTable()->Insert(acc))
		{
			RMSLogError(ACC_FLT_CREATION_FAILURE, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
			return false;
		}

		if(!AccUpdCalculation::Run(acc.line, acc.currency, broadcast))
		{
			RMSLogError(ACC_FLT_CREATION_FAILURE, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
			return false;
		}

		RMS_TRANS_END;
		return true;
	}

/**
 * \brief Update the account filter in database.
 *
 * \param[in] item the account filter item to be updated.
 * \param[in] broadcast the broadcast object.
 *
 * \return true if the account filter is successfully updated, otherwise false.
 *
 * \note This function will update the account filter in database if it is a root account filter or
 * it is not a root account filter but its path is in the path line map. If the account filter is not
 * a root account filter but its path is not in the path line map, it will not be updated.
 *
 * \note This function will broadcast the updated account filter to the RMS.
 */
	static bool UpdateAccFlt(const AccountUpdateItem &item, RMSRcdDistriProxy broadcast)
	{
		RMS_TRANS_BEGIN;

		Iterator<AccountFilter> iter(DBMGR_RMS->GetEngine());
		if(DBMGR_RMS->GetAccountFilterTable()->SelectByLine(iter, item.line()) <= 0)
		{
			RMSLogError(ACC_FLT_NOT_FOUND, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
			return false;
		}

		AccountFilter *acc_flt = iter.First();

		std::string prev_currency = acc_flt->currency;
		if(acc_flt->no_of_transaction > 0)
		{
			acc_flt->throttle_time.clear();
			acc_flt->throttle_index=0;
		}
		if(!MsgRcdConverter::FromAccMsgToRec(*acc_flt, item, true) || 
			!acc_flt->IsValid())
		{
			RMSLogError(INVALID_ACC_FLT, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
			return false;
		}
		if(item.nooftransaction()>0)
		{
			acc_flt->throttle_time.resize(item.nooftransaction());
			acc_flt->throttle_index=0;
		}
		if(!iter.Update())
		{
			RMSLogError(ACC_FLT_UPDATE_FAILURE, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
			return false;
		}

		if(!AccUpdCalculation::Run(item.line(), prev_currency.c_str(), broadcast))
		{
			RMSLogError(INVALID_ACC_FLT, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
			return false;
		}

		RMS_TRANS_END;
		return true;
	}

/**
 * @brief Delete an account filter from database
 *
 * @param[in] item the account update item to be deleted
 * @param[in] broadcast Record distribution proxy
 *
 * @return Success or not
 *
 * @note This function will delete the account filter in database if it is not root account filter.
 * If the account filter is root account filter or not found, it will return false.
 *
 * @note This function will broadcast the deleted account filter to the RMS.
 */
	static bool DeleteAccFlt(const AccountUpdateItem &item, RMSRcdDistriProxy broadcast)
	{
		if(item.line() <= 0)
		{
			RMSLogError(ACC_FLT_NOT_FOUND, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
			return false;
		}

		if(AccountFilter::IsRoot(item.line()))
		{
			RMSLogError(INVALID_ACC_FLT, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
			return false;
		}
		
		RMS_TRANS_BEGIN;
		Iterator<AccountFilter> iter(DBMGR_RMS->GetEngine());
		if(DBMGR_RMS->GetAccountFilterTable()->SelectByLine(iter, item.line()) <= 0)
		{
			RMSLogError(ACC_FLT_NOT_FOUND, item.path().c_str(), item.clientid().c_str(), item.account().c_str());
			return false;
		}

		Iterator<AccFlt> childs_iter(DBMGR_RMS->GetEngine());
		if(DBMGR_RMS->AccFltTbl()->SelectByParentLine(childs_iter, item.line()) > 0)
		{
			RMSLogError(ACC_FLT_DEL_FAILURE, item.path().c_str(), item.clientid().c_str(), item.account().c_str(), 
				"The folder to delete still contains accounts.");
			return false;
		}

		AccFlt *acc_flt = iter.First();
		broadcast.BroadcastAccFlt(acc_flt, true);
		iter.Remove();

		RMS_TRANS_END;
		return true;
	}
};

#endif