#ifndef __ACCOUNT_REQUEST_HANDLER_H__
#define __ACCOUNT_REQUEST_HANDLER_H__

#include "request_handler.h"
#include "account_request.pb.h"
#include "account_update.pb.h"
#include "rms_imdb_mgr.h"
#include "rms_mgr_ref.h"
#include "msg_header_express.h"
#include "msg_rcd_converter.h"

using namespace mercury::net::messages;

class AccountRequestHandler:public RequestHandler<AccountRequest, AccountUpdate, AccountFilter>
{
public:
/**
 * \brief Try to parse the query message from the given parameter.
 *
 * \param request a AccountRequest object to store the parsed result.
 * \param param a BuffRecvParam object which contains the received message.
 * \param result a RMSErrCode object to store the result of parsing.
 * \param error_msg a string to store the error message.
 *
 * \return true if the parsing is successful, false otherwise.
 */
	static bool TryParseQuery(AccountRequest &request, const mercury::net::BuffRecvParam &param,
		RMSErrCode &result, std::string &error_msg)
	{
		//assert(param.buff != NULL &&
			//param.header.msgtype == MSG_TYPE_ACCOUNT_QUERY);
		if(param.buff == NULL || param.header.msgtype != MSG_TYPE_ACCOUNT_QUERY)
		{
			return false;
		}

		if (!RequestHandler::Parse(request, param, result, error_msg))
		{
			return false;
		}

		LOG_TRANS(LOGGER, "%s Received AccountFilterRequest <%s, %s>.\n", MsgHeaderExpress(param.header).c_str(), 
			request.clientid().c_str(), request.tradingacct().c_str());
		return true;
	}

/**
 * \brief Fill in the brief_info with the client_id and account from the given
 *        AccountRequest object.
 *
 * \param brief_info a BriefInfo object to store the brief information.
 * \param request a AccountRequest object which contains the client_id and
 *        account.
 */
	static void GetBriefInfo(BriefInfo &brief_info, const AccountRequest &request)
	{
		brief_info.client_id = request.clientid();
		brief_info.account = request.tradingacct();
	}

/**
 * \brief Load account filter records from database according to the given
 *        AccountRequest object.
 *
 * \param iter a CompositeIterator object to store the account filter records.
 * \param request a AccountRequest object which contains the client_id and
 *        account.
 * \param result a RMSErrCode object to store the result of loading.
 * \param error_msg a string to store the error message.
 *
 * \return true if the loading is successful, false otherwise.
 */
	static bool LoadFromDB(CompositeIterator<AccountFilter> &iter, 
		const AccountRequest &request, RMSErrCode &result, std::string &error_msg)
	{
		try
		{
			iter.Reset();
			if(STRCMP(request.tradingacct().c_str(), "*") == 0)
			{
				if(STRCMP(request.clientid().c_str(), "*") == 0)	// select all.
				{
					DBMGR_RMS->AccFltTbl()->SelectAll(iter, dbEmptyParamList(), true);
				}
				else
				{
					if(DBMGR_RMS->GetAccountFilterTable()->SelectByLine(iter, dbInt4Param(1), true) != 1 ||
						DBMGR_RMS->GetAccountFilterTable()->SelectByClt(iter, dbStringParam(request.clientid().c_str()), true) < 0)
					{
						iter.Reset();
						result = RMSLogRetError(error_msg, CLIENT_NOT_FOUND,  request.clientid().c_str());
						return false;
					}
				}
			}
			else
			{
				DBMGR_RMS->GetAccountFilterTable()->SelectAccountTree(
					iter, request.clientid().c_str(), request.tradingacct().c_str(), true);
			}
		}
		catch(...)
		{
			result = RMSLogRetError(error_msg, UNEXPECTED_EXCEPTION);
			iter.Reset();
			return false;
		}
		return true;
	}

/**
 * \brief Generate a list of AccountUpdate messages from a list of AccountFilter records.
 *
 * This function will generate a list of AccountUpdate messages from the given list of AccountFilter records.
 *
 * \param reply_list The list of AccountUpdate messages to be generated.
 * \param msg_type The type of the message.
 * \param request_token The request token to be used in the message.
 * \param brief_info The brief information of the request.
 * \param records The list of AccountFilter records to be used to generate the messages.
 *
 * \return true if the generation is successful, false otherwise.
 */
	static bool GenerateReply(ReplyMsg &reply_list, MSG_TYPE &msg_type,
		google::protobuf::uint32 request_token, const BriefInfo &brief_info,
		IteratorBase<AccountFilter> &records)
	{
		reply_list.clear();
		msg_type = MSG_TYPE_ACCOUNT_UPDATE;
		for(AccountFilter *rcd = records.First(); rcd != NULL; rcd = records.Next())
		{
			AccountUpdate reply;
			reply.set_requesttoken(request_token);
			reply.set_clientid(brief_info.client_id);
			reply.set_account(brief_info.account);
			reply.clear_items();
			AccountUpdateItem *item = reply.add_items();
			if(item == NULL)
				continue;

			MsgRcdConverter::FromAccRecToMsg(*item, *rcd);
			reply_list.push_back(reply);
		}
		return true;
	}

/**
 * \brief Send a list of AccountUpdate messages to the sender.
 *
 * This function will send the given list of AccountUpdate messages to the sender.
 *
 * \param msg_type The type of the message.
 * \param reply_msg The list of messages to be sent.
 * \param header The header of the message.
 * \param recv_msg The received message.
 * \param error_msg The error message if the sending is not successful.
 *
 * \return true if the sending is successful, false otherwise.
 */
	static bool SendReply(MSG_TYPE msg_type, ReplyMsg &reply_msg, const MessageHeader &header, 
		const RecvMsg &recv_msg, std::string &error_msg)
	{
		int success_cnt = 0;
		bool bRet = RequestHandler::Reply(msg_type, reply_msg, header, recv_msg, error_msg, success_cnt);
		
		LOG_TRANS(LOGGER,  "%s Sending AccountFilterUpdate<%s, %s> (%d).\n",
			MsgHeaderExpress(header, 0, msg_type).c_str(),
			recv_msg.clientid().c_str(), recv_msg.tradingacct().c_str(), success_cnt);		
		return bRet;
	}

/**
 * \brief Return a string representation of the message type of the request message.
 *
 * \return A string representation of the message type of the request message.
 */
	static const char *GetRecvMsgTypeString()
	{
		return "AccountRequest";
	}

/**
 * \brief Return the message type of the request message.
 *
 * \return The message type of the request message.
 */
	static MSG_TYPE GetRecvMsgType()
	{
		return MSG_TYPE_ACCOUNT_QUERY;
	}
	
/**
 * \brief Return a string representation of the message type of the reply message.
 *
 * \return A string representation of the message type of the reply message.
 */
	static const char *GetReplyMsgTypeString()
	{
		return "AccountUpdate List";
	}

/**
 * \brief Return the message type of the reply message.
 *
 * \return The message type of the reply message.
 */
	static MSG_TYPE GetReplyMsgType()
	{
		return MSG_TYPE_ACCOUNT_UPDATE;
	}
};

#endif