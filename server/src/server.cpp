#include <asio.hpp>
#include <asio/ts/buffer.hpp>
#include <asio/ts/internet.hpp>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../../include/redis_wrapper/redis_wrapper.h"
#include "../include/handler.h"

#define ASYNC_REDIS_SERVER_LOG_INFO(msg)                                       \
  std::cout << "[INFO] " << msg << std::endl;
#define ASYNC_REDIS_SERVER_LOG_DEBUG(                                          \
    msg) /* std::cout << "[DEBUG] " << msg << std::endl; */

using asio::ip::tcp;

class RedisSession : public std::enable_shared_from_this<RedisSession> {
public:
  RedisSession(tcp::socket socket, RedisWrapper &redis_db)
      : socket_(std::move(socket)), redis_(redis_db) {}

  void start() {
    ASYNC_REDIS_SERVER_LOG_INFO(
        "Connection from " << socket_.remote_endpoint().address().to_string()
                           << ":" << socket_.remote_endpoint().port());
    do_read();
  }

private:
  // Parse a raw RESP byte string into argument vector.
  // Handles both inline commands ("SET key value\r\n") and RESP arrays
  // ("*3\r\n$3\r\nSET\r\n$3\r\nkey\r\n$5\r\nvalue\r\n").
  std::vector<std::string> parse_resp(const std::string &raw) {
    std::vector<std::string> args;
    if (raw.empty()) return args;

    if (raw[0] != '*') {
      // Inline command: split by spaces
      std::string s = raw;
      // Strip trailing \r\n
      if (s.size() >= 2 && s[s.size() - 2] == '\r' && s[s.size() - 1] == '\n')
        s = s.substr(0, s.size() - 2);
      else if (!s.empty() && s.back() == '\n')
        s.pop_back();
      if (!s.empty() && s.back() == '\r') s.pop_back();

      std::istringstream ss(s);
      std::string token;
      while (ss >> token) args.push_back(token);
      return args;
    }

    // RESP Array: *N\r\n$L\r\nDATA\r\n...
    size_t pos = 0;
    // Parse *N
    if (raw[pos] != '*') return args;
    ++pos;
    size_t num_end = raw.find("\r\n", pos);
    if (num_end == std::string::npos) return args;
    int num_elements = std::stoi(raw.substr(pos, num_end - pos));
    pos = num_end + 2;

    for (int i = 0; i < num_elements; ++i) {
      // Parse $L
      if (pos >= raw.size() || raw[pos] != '$') break;
      ++pos;
      size_t len_end = raw.find("\r\n", pos);
      if (len_end == std::string::npos) break;
      int len = std::stoi(raw.substr(pos, len_end - pos));
      pos = len_end + 2;

      // Parse DATA (exactly len bytes followed by \r\n)
      if (pos + len + 2 > raw.size()) break;
      args.push_back(raw.substr(pos, len));
      pos += len + 2;
    }
    return args;
  }

  std::string handleRequest(const std::string &request) {
    auto args = parse_resp(request);
    if (args.empty()) {
      return "-ERR Protocol error: empty command\r\n";
    }

    OPS op = string2Ops(args[0]);
    switch (op) {
    case OPS::PING:
      return "+PONG\r\n";
    case OPS::SET:
      return set_handler(args, redis_);
    case OPS::GET:
      return get_handler(args, redis_);
    case OPS::DEL:
      return del_handler(args, redis_);
    case OPS::INCR:
      return incr_handler(args, redis_);
    case OPS::DECR:
      return decr_handler(args, redis_);
    case OPS::EXPIRE:
      return expire_handler(args, redis_);
    case OPS::TTL:
      return ttl_handler(args, redis_);
    case OPS::HSET:
      return hset_handler(args, redis_);
    case OPS::HGET:
      return hget_handler(args, redis_);
    case OPS::HDEL:
      return hdel_handler(args, redis_);
    case OPS::HKEYS:
      return hkeys_handler(args, redis_);
    case OPS::LPUSH:
      return lpush_handler(args, redis_);
    case OPS::RPUSH:
      return rpush_handler(args, redis_);
    case OPS::LPOP:
      return lpop_handler(args, redis_);
    case OPS::RPOP:
      return rpop_handler(args, redis_);
    case OPS::LLEN:
      return llen_handler(args, redis_);
    case OPS::LRANGE:
      return lrange_handler(args, redis_);
    case OPS::SADD:
      return sadd_handler(args, redis_);
    case OPS::SREM:
      return srem_handler(args, redis_);
    case OPS::SISMEMBER:
      return sismember_handler(args, redis_);
    case OPS::SCARD:
      return scard_handler(args, redis_);
    case OPS::SMEMBERS:
      return smembers_handler(args, redis_);
    case OPS::ZADD:
      return zadd_handler(args, redis_);
    case OPS::ZREM:
      return zrem_handler(args, redis_);
    case OPS::ZRANGE:
      return zrange_handler(args, redis_);
    case OPS::ZCARD:
      return zcard_handler(args, redis_);
    case OPS::ZSCORE:
      return zscore_handler(args, redis_);
    case OPS::ZINCRBY:
      return zincrby_handler(args, redis_);
    case OPS::ZRANK:
      return zrank_handler(args, redis_);
    case OPS::FLUSHALL:
      return flushall_handler(redis_);
    case OPS::SAVE:
      return save_handler(redis_);
    default:
      return "-ERR unknown command '" + args[0] + "'\r\n";
    }
  }

  void do_read() {
    auto self(shared_from_this());
    asio::async_read_until(
        socket_, buffer_, "\r\n",
        [this, self](const asio::error_code &ec,
                     std::size_t bytes_transferred) {
          if (!ec) {
            std::istream is(&buffer_);
            std::string first_line;
            std::getline(is, first_line);
            // getline reads until \n and discards it; \r is kept
            // Reconstruct: line + "\n" gives original \r\n format
            std::string raw = first_line + "\n";

            if (first_line.empty()) {
              do_write("-ERR Protocol error: empty command\r\n");
              return;
            }

            if (first_line[0] != '*') {
              // Inline command — already have the full command
              ASYNC_REDIS_SERVER_LOG_DEBUG(
                  "Inline command: " << first_line);
              std::string response = handleRequest(raw);
              do_write(response);
              return;
            }

            // RESP Array: *N\r\n$L\r\nDATA\r\n...
            int numElements = 0;
            try {
              // first_line has trailing \r, so strip it
              std::string num_str = first_line.substr(1);
              if (!num_str.empty() && num_str.back() == '\r')
                num_str.pop_back();
              numElements = std::stoi(num_str);
            } catch (...) {
              do_write("-ERR Protocol error: invalid multi-bulk length\r\n");
              return;
            }

            // Read remaining bulk strings from buffer
            for (int i = 0; i < numElements * 2; ++i) {
              // For each element: one line for $L, one line for DATA
              // DATA may contain \r\n, but for text commands this works
              if (buffer_.size() == 0) {
                // Need more data — for simplicity, read the rest synchronously
                asio::error_code ec2;
                asio::read_until(socket_, buffer_, "\r\n", ec2);
                if (ec2) {
                  do_write("-ERR Protocol error: incomplete request\r\n");
                  return;
                }
              }
              std::string line;
              std::getline(is, line);
              raw += line + "\n";
            }

            ASYNC_REDIS_SERVER_LOG_DEBUG("RESP command (" << numElements << " args)");
            std::string response = handleRequest(raw);
            do_write(response);
          } else if (ec == asio::error::eof ||
                     ec == asio::error::connection_reset) {
            ASYNC_REDIS_SERVER_LOG_INFO(
                "Connection closed from "
                << socket_.remote_endpoint().address().to_string() << ":"
                << socket_.remote_endpoint().port());
          } else {
            ASYNC_REDIS_SERVER_LOG_INFO("Error on read: " << ec.message());
          }
        });
  }

  void do_write(const std::string &response) {
    auto self(shared_from_this());
    asio::async_write(
        socket_, asio::buffer(response),
        [this, self, response](const asio::error_code &ec,
                               std::size_t /*bytes_transferred*/) {
          if (!ec) {
            ASYNC_REDIS_SERVER_LOG_DEBUG("Sent response:\n" << response);
            do_read();
          } else if (ec == asio::error::eof ||
                     ec == asio::error::connection_reset) {
            ASYNC_REDIS_SERVER_LOG_INFO(
                "Connection closed from "
                << socket_.remote_endpoint().address().to_string() << ":"
                << socket_.remote_endpoint().port());
          } else {
            ASYNC_REDIS_SERVER_LOG_INFO("Error on write: " << ec.message());
          }
        });
  }

  tcp::socket socket_;
  asio::streambuf buffer_;
  RedisWrapper &redis_;
};

class RedisServer {
public:
  RedisServer(asio::io_context &io_context, unsigned short port)
      : acceptor_(io_context, tcp::endpoint(tcp::v4(), port)),
        redis_("example_db") {
    do_accept();
  }

private:
  void do_accept() {
    acceptor_.async_accept(
        [this](const asio::error_code &ec, tcp::socket socket) {
          if (!ec) {
            std::make_shared<RedisSession>(std::move(socket), redis_)->start();
          } else {
            ASYNC_REDIS_SERVER_LOG_INFO("Error on accept: " << ec.message());
          }
          do_accept();
        });
  }

  tcp::acceptor acceptor_;
  RedisWrapper redis_;
};

int main() {
  try {
    asio::io_context io_context;
    RedisServer server(io_context, 6380);
    io_context.run();
  } catch (std::exception &e) {
    std::cerr << "Exception: " << e.what() << std::endl;
  }

  return 0;
}
