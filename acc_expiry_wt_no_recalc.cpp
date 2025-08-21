#include <assert.h>
#include <boost/date_time/posix_time/ptime.hpp>
#include "common.h"
#include "utility.h"
#include "logger.h"
#include "rms_imdb_mgr.h"
#include "acc_expiry_wt_no_recalc.h"
#include "rms_error.h"
#include "session_base.h"
#include "tbl_positions.h"
#include "tbl_trading_session.h"
#include "tbl_order.h"
#include "rms_mgr_ref.h"

using namespace mercury::fastdb;


/**
 * Revert a position from half closed or closed to open.
 *
 * This function assumes that the position is half closed or closed, and
 * reverts the position to open. The position is updated with the closed
 * quantity, price, and settlement status, and the open quantity, price, and
 * date are set to zero. The position is then marked as open.
 *
 * @param[in] pos The position to be reverted.
 *
 * @return true if the position is reverted successfully, false otherwise.
 *
 * @pre The position must be half closed or closed.
 *
 * @note This function will update the position status to open, set the position
 * type to intraday, set the settlement status to outstanding, set the open
 * quantity and price to the closed quantity and price, set the closed quantity
 * and price to zero, and set the open date to the trade date.
 *
 * @note The position will be marked as open.
 */
bool RevertPosition(Positions *pos)
{
	//assert(pos != NULL);
	if(pos == NULL)
	{
		return false;
	}

	if(!pos->IsValid())
	{
		RMSLogError(INVALID_POS, pos->position_id, pos->client_id, pos->trading_acct);
		return false;
	}

	if(IS_NULL_OR_EMPTY(pos->ref_position_id))
	{
		RMSLogError(INVALID_POS, pos->position_id, pos->client_id, pos->trading_acct);
		return false;
	}

	if(pos->status == Positions::kStatusOpen)
	{
		RMSLogError(INVALID_POS, pos->position_id, pos->client_id, pos->trading_acct);
		return false;
	}

	LOG_DEBUG(LOGGER, "Reverting Position (%s, %s, %s) from %s (%s, %.2f, %.2f, %.2f, %.2f) to open (%s, %.2f, %.2f, 0, 0).\n", 
		pos->position_id, pos->client_id, pos->trading_acct,
		((pos->status == Positions::kStatusClosed) ? "Closed" : "Half Closed"), ((pos->side == Positions::kSideLong) ? "Long" : "Short"),
		pos->open_px, pos->open_qty, pos->closed_px, pos->closed_qty,
		 ((pos->side == Positions::kSideLong) ? "Short" : "Long"),
		 pos->closed_px, pos->closed_qty);

	pos->position_id = pos->ref_position_id;
	pos->ref_position_id = NULL;
	switch(pos->side)
	{
	case Positions::kSideLong:
		pos->side = Positions::kSideShort;
	case Positions::kSideShort:
		pos->side = Positions::kSideLong;
		break;
	}
	pos->status = Positions::kStatusOpen;
	pos->position_type = Positions::kPositionTypeIntraday;
	pos->settlement_status = Positions::kPositionStatusOutstanding;
	pos->open_qty = pos->closed_qty;
	pos->open_px = pos->closed_px;
	pos->closed_qty = 0;
	pos->closed_px = 0;
	pos->open_date = pos->trade_date = pos->closed_date;
	pos->closed_date = NULL;
	return true;
}


/**
 * \brief Close an intraday position by setting status to closed, closed_qty to open_qty, closed_px to open_px, and closed_date to the current time.
 *
 * \param pos The position to be closed.
 *
 * \return True if the position is closed successfully, false otherwise.
 *
 * \pre The position must have a valid position_id, client_id, trading_acct, and be an intraday position.
 *
 * \note This function will change the position status to closed, set closed_qty to open_qty, set closed_px to open_px, and set closed_date to the current time.
 *
 * \note The position will be closed with the same qty and px as open.
 */
bool IntradayImportClosePosition(Positions* pos)
{
	//assert(pos != NULL);
	if (pos == NULL)
	{
		return false;
	}

	if (!pos->IsValid())
	{
		RMSLogError(INVALID_POS, pos->position_id, pos->client_id, pos->trading_acct);
		return false;
	}

	if (pos->status == Positions::kStatusClosed)
	{
		RMSLogError(INVALID_POS, pos->position_id, pos->client_id, pos->trading_acct);
		return false;
	}

	pos->status = Positions::kStatusClosed;
	pos->closed_qty = pos->open_qty;
	pos->closed_px = pos->open_px;
	pos->closed_date = Pos::RefreshUpdateTime();
	return true;
}

/**
 * \brief Add a new position with given open qty, open price and side to the database, and broadcast the new position to all the clients.
 *
 * \param pos The position to be added.
 * \param open_qty The open quantity of the position.
 * \param open_price The open price of the position.
 * \param side The side of the position, either long or short.
 *
 * \return True if the position is added successfully, false otherwise.
 *
 * \pre The position must have a valid client_id, trading_acct, and the side must be either long or short.
 *
 * \note This function will create a new position ID, set the position status to open, set the position type to intraday, set the settlement status to outstanding, set the open quantity and price, set the closed quantity and price to zero, and set the open date to the current date.
 *
 * \note The position will be added with the given open quantity and price, and the given side.
 *
 * \note The position will be broadcast to all the clients.
 */
bool AccExpiryWtNoRecalc::IntradayImportAddNetOffPosition(Positions* pos, real8 open_qty, real8 open_price, int1 side)
{
	if (pos == NULL)
	{
		return false;
	}

	if (!pos->IsValid())
	{
		RMSLogError(INVALID_POS, pos->position_id, pos->client_id, pos->trading_acct);
		return false;
	}
	std::string isoString = boost::posix_time::to_iso_string(boost::posix_time::microsec_clock::universal_time());
	std::string date = isoString.substr(0, 8);
	// Create a new position ID
	std::string position_id;
	DBMGR_RMS->GetPositionsTable()->GetNotUsedPositionID(position_id);
	pos->position_id = position_id.c_str();

	// Update position fields
	pos->ref_position_id = NULL;
	pos->side = side;
	pos->status = Positions::kStatusOpen;
	pos->position_type = Positions::kPositionTypeIntraday;
	pos->settlement_status = Positions::kPositionStatusOutstanding;
	pos->open_qty = open_qty;
	pos->open_px = open_price;
	pos->closed_qty = 0;
	pos->closed_px = 0;
	pos->open_date = pos->open_date;
	pos->trade_date = pos->trade_date;
	pos->closed_date = pos->closed_date;

	LOG_DEBUG(LOGGER, "Prepared Add net Position (%s, %s, %s) to open (%s, %.2f, %.2f, 0, 0), pos->open_date:%s, pos->closed_date:%s, pos->trade_date:%s.\n",
		pos->position_id, pos->client_id, pos->trading_acct,((pos->side == Positions::kSideLong) ? "Short" : "Long"),pos->open_px, pos->open_qty, pos->open_date, pos->closed_date, pos->trade_date);
	// Insert the new position into the database
	if (!DBMGR_RMS->GetPositionsTable()->Insert(*pos))
	{
		RMSLogError(POS_CREATION_FAILURE, pos->position_id);
		return false;
	}
	//LOG_DEBUG(LOGGER, "Add position_id:%s to Broadcast.\n", pos->position_id);
	broadcast.BroadcastPos(pos);
	return true;
}

/**
 * Net off positions for a given client and account.
 *
 * This function retrieves all positions for the given client and account, and
 * then checks if there are any long and short positions in the same instrument.
 * If there are, then it sums up the long and short positions and creates a new
 * position which is the net off position. The new position is then inserted into
 * the database. Finally, all positions that were net off are deleted from the
 * database.
 *
 * @param[in] client_id Client ID to net off positions for.
 * @param[in] account Account to net off positions for.
 *
 * @return true if successful, false otherwise.
 */
bool AccExpiryWtNoRecalc::NetOffPositions(const char* client_id, const char* account)
{
	// Create an iterator to iterate over the positions in the database
	Iterator<Positions> pos_iter(DBMGR_RMS->GetEngine());
	// Create a key helper to create a key for searching in the database
	ImdbHelper::KeyHelper keyhelper;

	// Create a key for searching in the database using the account and client_id variables
	ImdbHelper::KeyType Searchkey = keyhelper.GetKey(account, client_id);

	// Retrieve positions from the database using the key
	int count = DBMGR_RMS->GetPositionsTable()->SelectByHashKeyAccNClt(pos_iter, Searchkey);
	//LOG_DEBUG(LOGGER, "Retrieved %d positions from database,account:%s, client_id:%s\n", count, account, client_id);
	std::unordered_set<std::string> position_id_set;
	position_id_set.clear();
	// If there are positions to process
	if (count > 0)
	{
		//LOG_DEBUG(LOGGER, "Retrieved %d positions from database\n", count);
		// Loop through the positions
		for (Positions* pos = pos_iter.First(); pos != NULL; pos = pos_iter.Next())
		{
			//LOG_DEBUG(LOGGER, "pos->position_id:%s, pos->client_id:%s, pos->trading_acct:%s, pos->open_qty:%f, pos->open_px:%f,pos->trade_date:%s, pos->trading_session_id:%s\n", pos->position_id, pos->client_id, pos->trading_acct, pos->open_qty, pos->open_px, pos->trade_date, pos->trading_session_id);
			if (pos->status == Positions::kStatusClosed || pos->settlement_status == Positions::kPositionStatusSettled || IS_NULL_OR_EMPTY(pos->trade_date) || IS_NULL_OR_EMPTY(pos->trading_session_id))
				continue;
			if ((std::find(position_id_set.begin(), position_id_set.end(), pos->position_id)) == position_id_set.end())
			{
				Iterator<Positions> net_pos_iter(DBMGR_RMS->GetEngine());
				ImdbHelper::KeyHelper keyhelper1;
				ImdbHelper::KeyType NetSearchkey = keyhelper1.GetKey(pos->trading_acct, pos->instrument, pos->client_id, pos->product, pos->exchange);
				int count = DBMGR_RMS->GetPositionsTable()->SelectByHashKeyAccNInsNCltNPrdNXchg(net_pos_iter, NetSearchkey);
				if (count > 1)
				{
					//LOG_DEBUG(LOGGER, "%d Record for pos->client_id:%s, pos->exchange:%s, pos->trading_acct:%s, pos->product:%s, pos->instrument:%s\n"
					//	, count, pos->client_id, pos->exchange, pos->trading_acct, pos->product, pos->instrument);
					real8 net_qty = 0.0, long_net_qty = 0.0, short_net_qty = 0.0;
					real8 long_net_amt = 0.0, short_net_amt = 0.0;
					real8 net_price = 0.0;
					int1 net_side;
					for (Positions* cur_pos = net_pos_iter.First(); cur_pos != NULL; cur_pos = net_pos_iter.Next())
					{
						LOG_DEBUG(LOGGER, "cur_pos->position_id:%s, cur_pos->client_id:%s, cur_pos->exchange:%s, cur_pos->trading_acct:%s, cur_pos->product:%s, cur_pos->instrument:%s,cur_pos->open_qty:%f, cur_pos->open_px:%f\n"
							, cur_pos->position_id, cur_pos->client_id, cur_pos->exchange, cur_pos->trading_acct, cur_pos->product, cur_pos->instrument, cur_pos->open_qty, cur_pos->open_px);
						LOG_DEBUG(LOGGER, "cur_pos->status:%d, cur_pos->trade_date:%s, cur_pos->trading_session_id:%s\n",cur_pos->status, cur_pos->trade_date, cur_pos->trading_session_id);
						if (cur_pos->status == Positions::kStatusClosed || cur_pos->settlement_status == Positions::kPositionStatusSettled || IS_NULL_OR_EMPTY(cur_pos->trade_date) || IS_NULL_OR_EMPTY(cur_pos->trading_session_id))
							continue;
						if (cur_pos->side == Positions::kSideLong)
						{
							long_net_qty += (cur_pos->open_qty - cur_pos->closed_qty);
							//LOG_DEBUG(LOGGER, "long_net_qty:%f\n", long_net_qty);
							long_net_amt += ((cur_pos->open_qty - cur_pos->closed_qty) * cur_pos->open_px);
						}
						else
						{
							short_net_qty += (cur_pos->open_qty - cur_pos->closed_qty);
							//LOG_DEBUG(LOGGER, "short_net_qty:%f\n",short_net_qty);
							short_net_amt += ((cur_pos->open_qty - cur_pos->closed_qty) * cur_pos->open_px);
						}
						//LOG_DEBUG(LOGGER, "long_net_qty:%s, short_net_qty:%f, net_price:%f\n", long_net_qty, short_net_qty, net_price);
						//net_price += cur_pos->open_px;
						position_id_set.insert(cur_pos->position_id);
						//LOG_DEBUG(LOGGER, "Inserted to set cur_pos->position_id:%s,position_id_set.size():%d\n", cur_pos->position_id, position_id_set.size());
					}
					//LOG_DEBUG(LOGGER, "long_net_qty:%f, short_net_qty:%f, net_price:%f, position_id_set.size():%d\n", long_net_qty, short_net_qty, net_price, position_id_set.size());
					if (long_net_qty > short_net_qty)
					{
						net_qty = long_net_qty - short_net_qty;
						net_side = Positions::kSideLong;
						net_price = (long_net_amt - short_net_amt)/ net_qty;
					}
					else if (short_net_qty > long_net_qty)
					{
						net_qty = short_net_qty - long_net_qty;
						net_side = Positions::kSideShort;
						net_price = (short_net_amt - long_net_amt)/ net_qty;
					}

					if (short_net_qty != long_net_qty)
					{
						//net_price = (net_price / count);
						//LOG_DEBUG(LOGGER, "Insert new pos net_qty:%f, net_price:%f, net_side:%d\n", net_qty, net_price, net_side);
						if (!IntradayImportAddNetOffPosition(pos, net_qty, net_price, net_side))
						{
							LOG_ERROR(LOGGER, "Failed to Insert New Net position.\n");
							//RMSLogError(POS_CREATION_FAILURE, pos.positionid().c_str());
							return false;
						}
						//broadcast.BroadcastPos(pos);
					}
				}
				//LOG_DEBUG(LOGGER, "BroadCast positions.\n");
			}
		}
	}
	// Delete all positions got in position_id_set
	for (const auto& position_id : position_id_set)
	{
		LOG_DEBUG(LOGGER, "remove positionkey:%s|%s|%s\n", position_id.c_str(), account, client_id);
		Iterator<Positions> delete_pos_iter(DBMGR_RMS->GetEngine());
		//ImdbHelper::KeyHelper keyhelper;
		//ImdbHelper::KeyType Searchkey = keyhelper.GetKey(position_id.c_str(), account, client_id);
		//if (DBMGR_RMS->GetPositionsTable()->SelectByHashKeyPosIDNAccNClt(delete_pos_iter, Searchkey) > 0)
		//{
		//	Pos* pos = delete_pos_iter.First();
		if (DBMGR_RMS->GetPositionsTable()->SelectByPositionID(delete_pos_iter, dbStringParam(position_id.c_str())) > 0)
		{
			LOG_DEBUG(LOGGER, "delete_pos_iter->position_id:%s\n", delete_pos_iter->position_id);
			for (Positions* del_pos = delete_pos_iter.First(); del_pos != NULL; del_pos = delete_pos_iter.Next())
			{
				//LOG_DEBUG(LOGGER, "Delete position_id:%s.\n", del_pos->position_id);
				broadcast.BroadcastPos(del_pos, true);
			}

			if (!delete_pos_iter.Remove())
			{
				//LOG_DEBUG(LOGGER, "Delete failed for all positions got in delete_pos_iter:%s.\n",position_id.c_str());
				RMSLogError(POS_UPDATE_FAILURE, position_id.c_str());
				//	return false;
			}			
			LOG_DEBUG(LOGGER, "erase position_id:%s.\n", position_id.c_str());
			position_id_set.erase(position_id);	
		}
	}
	//Close all positions got in position_id_set
	/*for (const auto& position_id : position_id_set)
	{
		//LOG_DEBUG(LOGGER, "Close positionkey:%s|%s|%s\n", position_id.c_str(), account, client_id);
		Iterator<Positions> close_pos_iter(DBMGR_RMS->GetEngine());
		if (DBMGR_RMS->GetPositionsTable()->SelectByPositionID(close_pos_iter, dbStringParam(position_id.c_str())) > 0)
		{
			LOG_DEBUG(LOGGER, "close_pos_iter->position_id:%s\n", close_pos_iter->position_id);
			for (Positions* close_pos = close_pos_iter.First(); close_pos != NULL; close_pos = close_pos_iter.Next())
			{
				// change the open position into closed position.
				if (IntradayImportClosePosition(close_pos))
				{
					if (!close_pos_iter.Update())
					{
						RMSLogError(POS_UPDATE_FAILURE, close_pos->position_id);
					}
					broadcast.BroadcastPos(close_pos, true);
				}
			}
			//LOG_DEBUG(LOGGER, "Close position_id:%s.\n", position_id.c_str());
			position_id_set.erase(position_id);
		}
	}*/
	position_id_set.clear();
	
	return true;
}


/**
 * Initialize the object.
 * @param broadcast If true, the positions after being changed will be broadcasted to all other RMS nodes.
 * @return Whether the initialization is successful.
 */
bool AccExpiryWtNoRecalc::Init(RMSRcdDistriProxy broadcast)
{
	this->broadcast = broadcast;
	return true;
}

/**
 * Expire the orders and positions under account.
 * Will not cause recalculation of the account.
 * @param client_id The client id.
 * @param account The account.
 * @return Whether any orders/positions are expired.
 */
bool AccExpiryWtNoRecalc::Run(const char *client_id, const char *account)
{
	//assert(!IS_NULL_OR_EMPTY(client_id) && !IS_NULL_OR_EMPTY(account));
	if( IS_NULL_OR_EMPTY(client_id) || IS_NULL_OR_EMPTY(account) )
	{
		return false;
	}

	bool rst = false;
	//LOG_DEBUG(LOGGER, "IMPORT_HELPER->IsFullImport():%s.\n", IMPORT_HELPER->IsFullImport() ? "full" : "Delta");
	if (!IMPORT_HELPER->IsFullImport())
	{
		NetOffPositions(client_id, account);
	}
	/* ??? No need for position expiry for intraday imports, only need to exire on full import
	if(!IMPORT_HELPER->IsFullImport()) 
	{
		Iterator<Positions> pos_iter(DBMGR_RMS->GetEngine());
		//HASHKEYTYPEC Searchkey = HashHelper::GetHashKey(account, client_id);
		ImdbHelper::KeyHelper keyhelper;
		ImdbHelper::KeyType Searchkey = keyhelper.GetKey(account, client_id);

		if(DBMGR_RMS->GetPositionsTable()->SelectByHashKeyAccNClt(pos_iter, Searchkey) <= 0)
		//if(DBMGR_RMS->GetPositionsTable()->SelectByAccNClt(pos_iter, AccNClt(account, client_id)) <= 0)
		{
			//LOG_DEBUG(LOGGER, "Account(%s, %s) has no positions to be checked for expiry.\n", client_id, account);
		}
		else
		{
			for(Positions *pos = pos_iter.First(); pos != NULL; pos = pos_iter.Next())
			{
				LOG_DEBUG(LOGGER, "pos->position_id:%s, pos->client_id:%s, pos->trading_acct:%s, pos->open_qty:%f, pos->open_px:%f\n", pos->position_id, pos->client_id, pos->trading_acct,pos->open_qty,pos->open_px);
				std::string trade_date;
				if(!IS_NULL_OR_EMPTY(pos->trading_session_id))
				{
					// if position status=open and open date < today => remove
					// if position status=closed and close date < today => remove
					// if position status=closed and open date >= today => keep the record
					// if position status=closed and open date < today and close date>=today, then 
					// if position id exist in position file, update  open qty for the record
					// else change the closed position record into an open position. A new field close_position_id must be added into this table to support this.

					// Get open time.
					boost::posix_time::ptime open_time;	// has time part.
					if(!Utility::GetDateTimeFromStr(pos->open_date, open_time))
					{
						RMSLogError(INVALID_DATE, pos->open_date,"Position OpenDate");
						continue;
					}

					// Get trad_ss_date.
					Iterator<TradingSession> trd_ss_iter(DBMGR_RMS->GetEngine());
					if(DBMGR_RMS->GetTradingSessionTable()->SelectByTrdSsID(trd_ss_iter, TradingSessionTable::TrdSsIDParam(pos->trading_session_id), true) <= 0)
					{
						RMSLogError(TRD_SS_NOT_FOUND, 	pos->trading_session_id, "Position", pos->position_id, pos->client_id, pos->trading_acct);
						continue;	// skip remove step.
					}
					boost::posix_time::ptime trad_ss_date;
					trade_date = trd_ss_iter.Get()->business_date;
					if(!Utility::GetDateFromStr(trd_ss_iter.Get()->business_date, trad_ss_date))
					{
						RMSLogError(INVALID_DATE, trd_ss_iter.Get()->business_date,"Trading Session BusinessDate");
						continue;
					}

					// no matter what status the position is, when open time is no earlier than trade date (today), ignore this position.
					if(open_time >= trad_ss_date)
						continue;

					if(pos->status == Positions::kStatusHalfClosed || pos->status == Positions::kStatusClosed)
					{
						boost::posix_time::ptime closed_time;	// has time part.
						if(!Utility::GetDateTimeFromStr(pos->closed_date, closed_time))
						{
							RMSLogError(INVALID_DATE, pos->closed_date,"Position ClosedDate");
							continue;
						}

						if(closed_time >= trad_ss_date) // here open_time < trad_ss_date
						{
							// change the closed / half closed position into open position.
							if(RevertPosition(pos))
							{
								if(!pos_iter.Update())
								{
									RMSLogError(POS_UPDATE_FAILURE, pos->position_id);
								}
							}
							continue;
						}
					}
				}

				// Position is obligated to be deleted here.
				LOG_INFO(LOGGER, "Position (%s, %s, %s, %s, %s, open(%s) closed(%s), trade_date(%s)) is expired.\n", pos->position_id, pos->client_id, pos->trading_acct, pos->trade_date, pos->trading_session_id,
					pos->open_date,pos->closed_date,trade_date.c_str());
				
				broadcast.BroadcastPos(pos, true);
				rst = true;
				pos_iter.Remove();
			}
		}
	}
	*/
	Iterator<Order> ord_iter(DBMGR_RMS->GetEngine());
	//HASHKEYTYPEC Searchkey = HashHelper::GetHashKey(account, client_id);
	ImdbHelper::KeyHelper keyhelper;
	ImdbHelper::KeyType Searchkey = keyhelper.GetKey(account, client_id);
	
	//if(DBMGR_RMS->GetOrderTable()->SelectByAccNClt(ord_iter, AccNClt(account, client_id)) <= 0)
	if(DBMGR_RMS->GetOrderTable()->SelectByHashKeyAccNClt(ord_iter, Searchkey) <= 0)
	{
		//LOG_DEBUG(LOGGER, "Account(%s, %s) has no orders to be checked for expiry.\n", client_id, account);
	}
	else
	{
		for(Order *ord = ord_iter.First(); ord != NULL; ord = ord_iter.Next())
		{
			if(!IS_NULL_OR_EMPTY(ord->expire_date) && !IS_NULL_OR_EMPTY(ord->trading_session_id))
			{
				boost::posix_time::ptime my_date;
				if(!Utility::GetDateFromStr(ord->expire_date, my_date))
				{
					RMSLogError(INVALID_DATE, ord->expire_date,"Order ExpiredDate");
					continue;
				}
				Iterator<TradingSession> trd_ss_iter(DBMGR_RMS->GetEngine());
				if(DBMGR_RMS->GetTradingSessionTable()->SelectByTrdSsID(trd_ss_iter, TradingSessionTable::TrdSsIDParam(ord->trading_session_id), true) <= 0)
				{
					RMSLogError(TRD_SS_NOT_FOUND, 
						ord->trading_session_id, "Order", ord->order_id, ord->client_id, ord->trading_acct);
					continue;
				}
				boost::posix_time::ptime trad_ss_date;
				if(!Utility::GetDateFromStr(trd_ss_iter.Get()->business_date, trad_ss_date))
				{
					RMSLogError(INVALID_DATE, trd_ss_iter.Get()->business_date,"TradingSession BusinessDate");
					continue;
				}
				if(my_date >= trad_ss_date)
				{
					continue;
				}
			}

			// Order is obligated to be delete here.
			LOG_INFO(LOGGER, "Order (%s, %s, %s, %s, %s) is expired.\n", ord->order_id, ord->client_id, ord->trading_acct, ord->expire_date, ord->trading_session_id);
			rst = true;
			ord_iter.Remove();
		}
	}
	//LOG_DEBUG(LOGGER, "exit rst: %s.\n", (rst ? "true" : "false"));
	return rst;
}
/**
 * Clear all records from Positions table.
 * This function is used to clear out positions when doing a full import.
 * @return true if success, false otherwise.
 */
bool AccExpiryWtNoRecalc::ClearPositions()
{
	Iterator<Positions> pos_iter(DBMGR_RMS->GetEngine());
	int count = DBMGR_RMS->GetPositionsTable()->SelectAll(pos_iter, dbEmptyParamList());
	if (count > 0)
	{
		for (Positions *pos = pos_iter.First(); pos != NULL; pos = pos_iter.Next())
		{
			broadcast.BroadcastPos(pos, true);
		}
		pos_iter.RemoveAll();
		LOG_INFO(LOGGER, "%d records are removed from Positions table\n", count);
	}
	return true;
}
// -----------------------------------------------------------------------------------------------------------------------------------------------------------------