#include "Config.hpp"

#include <yaml-cpp/yaml.h>
#include <signal.h>
#include <cstdlib>
#include <set>
#include <sstream>
#include <stdexcept>

static std::string	readString(const YAML::Node &node, const std::string &fallback)
{
	if (!node || node.IsNull())
		return (fallback);
	return (node.as<std::string>());
}

static int	readInt(const YAML::Node &node, int fallback)
{
	if (!node || node.IsNull())
		return (fallback);
	return (node.as<int>());
}

static bool	readBool(const YAML::Node &node, bool fallback)
{
	if (!node || node.IsNull())
		return (fallback);
	return (node.as<bool>());
}

static AutoRestart	readAutorestart(const YAML::Node &node)
{
	std::string	value;

	if (!node || node.IsNull())
		return (AutoRestart::Unexpected);
	value = node.as<std::string>();
	if (value == "always" || value == "true")
		return (AutoRestart::Always);
	if (value == "never" || value == "false")
		return (AutoRestart::Never);
	if (value == "unexpected")
		return (AutoRestart::Unexpected);
	throw std::runtime_error("invalid autorestart value: " + value);
}

static std::vector<int>	readExitcodes(const YAML::Node &node)
{
	std::vector<int>	codes;

	if (!node || node.IsNull())
	{
		codes.push_back(0);
		return (codes);
	}
	if (node.IsSequence())
	{
		for (std::size_t i = 0; i < node.size(); ++i)
			codes.push_back(node[i].as<int>());
		return (codes);
	}
	codes.push_back(node.as<int>());
	return (codes);
}

static int	readStopsignal(const YAML::Node &node)
{
	std::string	value;

	if (!node || node.IsNull())
		return (SIGTERM);
	if (node.IsScalar())
	{
		try
		{
			return (node.as<int>());
		}
		catch (const YAML::Exception &)
		{
			value = node.as<std::string>();
		}
	}
	if (value.rfind("SIG", 0) == 0)
		value = value.substr(3);
	static const std::map<std::string, int>	signals = {
		{"HUP", SIGHUP}, {"INT", SIGINT}, {"QUIT", SIGQUIT}, {"ILL", SIGILL},
		{"TRAP", SIGTRAP}, {"ABRT", SIGABRT}, {"BUS", SIGBUS}, {"FPE", SIGFPE},
		{"KILL", SIGKILL}, {"USR1", SIGUSR1}, {"SEGV", SIGSEGV}, {"USR2", SIGUSR2},
		{"PIPE", SIGPIPE}, {"ALRM", SIGALRM}, {"TERM", SIGTERM}, {"CHLD", SIGCHLD},
		{"CONT", SIGCONT}, {"STOP", SIGSTOP}, {"TSTP", SIGTSTP}, {"TTIN", SIGTTIN},
		{"TTOU", SIGTTOU}, {"URG", SIGURG}, {"XCPU", SIGXCPU}, {"XFSZ", SIGXFSZ},
		{"VTALRM", SIGVTALRM}, {"PROF", SIGPROF}, {"WINCH", SIGWINCH}, {"IO", SIGIO},
		{"SYS", SIGSYS}
	};
	std::map<std::string, int>::const_iterator	found;

	found = signals.find(value);
	if (found == signals.end())
		throw std::runtime_error("invalid stopsignal: " + value);
	return (found->second);
}

static void	checkKeys(const YAML::Node &node, const std::set<std::string> &allowed,
	const std::string &context)
{
	if (!node.IsMap())
		throw std::runtime_error(context + ": expected a map");
	for (YAML::const_iterator it = node.begin(); it != node.end(); ++it)
	{
		std::string	key;

		key = it->first.as<std::string>();
		if (allowed.count(key) == 0)
			throw std::runtime_error(context + ": unknown key " + key);
	}
}

static void	readStdio(const YAML::Node &node, std::string &path, bool &discard)
{
	std::string	value;

	path.clear();
	discard = false;
	if (!node || node.IsNull())
	{
		discard = true;
		return ;
	}
	value = node.as<std::string>();
	if (value.empty() || value == "discard" || value == "/dev/null")
	{
		discard = true;
		return ;
	}
	path = value;
}

static mode_t	readUmask(const YAML::Node &node, bool &has_umask)
{
	std::string	value;

	has_umask = false;
	if (!node || node.IsNull())
		return (0);
	has_umask = true;
	if (!node.IsScalar())
		throw std::runtime_error("umask is invalid");
	value = node.as<std::string>();
	if (value.empty() || value.size() > 4 || value.find_first_not_of("01234567") != std::string::npos)
		throw std::runtime_error("umask is invalid: " + value);
	return (static_cast<mode_t>(std::stoul(value, nullptr, 8)));
}

static std::map<std::string, std::string>	readEnv(const YAML::Node &node)
{
	std::map<std::string, std::string>	env;

	if (!node || node.IsNull())
		return (env);
	if (!node.IsMap())
		throw std::runtime_error("env must be a map");
	for (YAML::const_iterator it = node.begin(); it != node.end(); ++it)
		env[it->first.as<std::string>()] = it->second.as<std::string>();
	return (env);
}

static std::vector<std::string>	splitCommand(const std::string &cmd)
{
	std::vector<std::string>	args;
	std::string					current;
	char						quote;
	std::size_t					i;

	quote = 0;
	i = 0;
	while (i < cmd.size())
	{
		if (quote)
		{
			if (cmd[i] == quote)
				quote = 0;
			else
				current.push_back(cmd[i]);
		}
		else if (cmd[i] == '\'' || cmd[i] == '"')
			quote = cmd[i];
		else if (cmd[i] == ' ' || cmd[i] == '\t')
		{
			if (!current.empty())
			{
				args.push_back(current);
				current.clear();
			}
		}
		else
			current.push_back(cmd[i]);
		++i;
	}
	if (quote)
		throw std::runtime_error("unterminated quote in cmd: " + cmd);
	if (!current.empty())
		args.push_back(current);
	if (args.empty())
		throw std::runtime_error("empty cmd");
	return (args);
}

static void	validateProgram(ProgramConfig &program)
{
	if (program.name.empty())
		throw std::runtime_error("program name is empty");
	if (program.cmd.empty())
		throw std::runtime_error(program.name + ": cmd is required");
	program.args = splitCommand(program.cmd);
	if (program.numprocs < 1)
		throw std::runtime_error(program.name + ": numprocs must be >= 1");
	if (program.starttime < 0)
		throw std::runtime_error(program.name + ": starttime must be >= 0");
	if (program.startretries < 0)
		throw std::runtime_error(program.name + ": startretries must be >= 0");
	if (program.stoptime < 0)
		throw std::runtime_error(program.name + ": stoptime must be >= 0");
	if (program.stopsignal < 1 || program.stopsignal >= NSIG)
		throw std::runtime_error(program.name + ": stopsignal is invalid");
	if (program.exitcodes.empty())
		throw std::runtime_error(program.name + ": exitcodes is empty");
	if (program.has_umask && program.umask_value > 0777)
		throw std::runtime_error(program.name + ": umask is invalid");
}

static ProgramConfig	readProgram(const std::string &name, const YAML::Node &node)
{
	static const std::set<std::string>	keys = {
		"cmd", "numprocs", "autostart", "autorestart", "exitcodes", "starttime",
		"startretries", "stopsignal", "stoptime", "stdout", "stderr", "env",
		"workingdir", "umask", "user", "pty"
	};
	ProgramConfig	program;

	checkKeys(node, keys, name);
	program.name = name;
	program.cmd = readString(node["cmd"], "");
	program.numprocs = readInt(node["numprocs"], 1);
	program.autostart = readBool(node["autostart"], true);
	program.autorestart = readAutorestart(node["autorestart"]);
	program.exitcodes = readExitcodes(node["exitcodes"]);
	program.starttime = readInt(node["starttime"], 1);
	program.startretries = readInt(node["startretries"], 3);
	program.stopsignal = readStopsignal(node["stopsignal"]);
	program.stoptime = readInt(node["stoptime"], 10);
	readStdio(node["stdout"], program.stdout_path, program.stdout_discard);
	readStdio(node["stderr"], program.stderr_path, program.stderr_discard);
	program.env = readEnv(node["env"]);
	program.workingdir = readString(node["workingdir"], "");
	program.user = readString(node["user"], "");
	program.umask_value = readUmask(node["umask"], program.has_umask);
	program.pty = readBool(node["pty"], false);
	return (program);
}

Config	loadConfig(const std::string &path)
{
	Config		config;
	YAML::Node	root;
	YAML::Node	programs;

	static const std::set<std::string>	keys = {
		"logfile", "loglevel", "syslog", "webhook", "sockfile", "pidfile", "user", "programs"
	};

	root = YAML::LoadFile(path);
	checkKeys(root, keys, "config");
	config.logfile = readString(root["logfile"], "taskmaster.log");
	config.sockfile = readString(root["sockfile"], "/tmp/taskmaster.sock");
	config.pidfile = readString(root["pidfile"], "/tmp/taskmaster.pid");
	config.user = readString(root["user"], "");
	config.syslog = readBool(root["syslog"], false);
	config.loglevel = readString(root["loglevel"], "info");
	if (config.loglevel != "debug" && config.loglevel != "info"
		&& config.loglevel != "warn" && config.loglevel != "error")
		throw std::runtime_error("invalid loglevel: " + config.loglevel);
	config.webhook = readString(root["webhook"], "");
	if (!config.webhook.empty() && (config.webhook.rfind("http://", 0) != 0
		|| config.webhook.size() <= 7
		|| config.webhook.find_first_of(" \t\r\n") != std::string::npos))
		throw std::runtime_error("webhook must be an http:// URL");
	programs = root["programs"];
	if (!programs || !programs.IsMap() || programs.size() == 0)
		throw std::runtime_error("config must contain a programs map");
	for (YAML::const_iterator it = programs.begin(); it != programs.end(); ++it)
	{
		ProgramConfig	program;

		program = readProgram(it->first.as<std::string>(), it->second);
		validateProgram(program);
		config.programs.push_back(program);
	}
	if (config.logfile.empty())
		throw std::runtime_error("logfile path is empty");
	if (config.sockfile.empty())
		throw std::runtime_error("sockfile path is empty");
	if (config.pidfile.empty())
		throw std::runtime_error("pidfile path is empty");
	return (config);
}
