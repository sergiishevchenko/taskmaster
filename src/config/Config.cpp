#include "Config.hpp"

#include <yaml-cpp/yaml.h>
#include <csignal>
#include <cstdlib>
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
	return (AutoRestart::Unexpected);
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
	if (value == "TERM")
		return (SIGTERM);
	if (value == "KILL")
		return (SIGKILL);
	if (value == "INT")
		return (SIGINT);
	if (value == "QUIT")
		return (SIGQUIT);
	if (value == "HUP")
		return (SIGHUP);
	if (value == "USR1")
		return (SIGUSR1);
	if (value == "USR2")
		return (SIGUSR2);
	return (SIGTERM);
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
	if (node.IsScalar())
	{
		value = node.as<std::string>();
		return (static_cast<mode_t>(std::stoul(value, nullptr, 8)));
	}
	return (0);
}

static std::map<std::string, std::string>	readEnv(const YAML::Node &node)
{
	std::map<std::string, std::string>	env;

	if (!node || !node.IsMap())
		return (env);
	for (YAML::const_iterator it = node.begin(); it != node.end(); ++it)
		env[it->first.as<std::string>()] = it->second.as<std::string>();
	return (env);
}

static ProgramConfig	readProgram(const std::string &name, const YAML::Node &node)
{
	ProgramConfig	program;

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
	program.umask_value = readUmask(node["umask"], program.has_umask);
	return (program);
}

Config	loadConfig(const std::string &path)
{
	Config		config;
	YAML::Node	root;
	YAML::Node	programs;

	root = YAML::LoadFile(path);
	config.logfile = readString(root["logfile"], "taskmaster.log");
	programs = root["programs"];
	if (programs && programs.IsMap())
	{
		for (YAML::const_iterator it = programs.begin(); it != programs.end(); ++it)
			config.programs.push_back(readProgram(it->first.as<std::string>(), it->second));
	}
	return (config);
}
