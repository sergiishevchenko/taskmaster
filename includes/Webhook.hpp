#ifndef WEBHOOK_HPP
# define WEBHOOK_HPP

# include <string>

bool	sendWebhook(const std::string &url, const std::string &event,
			const std::string &process, int status);

#endif
