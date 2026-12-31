#pragma once

#include "NginxImport.hpp"
#include "Workload/TrafficPlan.hpp"
#include <optional>
#include <string>
#include <vector>

namespace scalebench {

    enum class Mode {
        Simulate,
        Import,
        Run,
        Capacity,
        Compare,
        Optimize
    };

    struct ServiceConfig {
        std::string name;
        std::string image;
        int port; // 0 selects the port from Compose.
        Endpoint readiness;
    };

    struct CapacitySettings {
        int start = 50;
        int maximum = 1000;
        int precision = 10;
        int seconds = 5;
        int p95_ms = 200;
        double max_error_percent = 1;
    };

    struct Options {
        CapacitySettings capacity;
        std::vector<ServiceConfig> services;
        Mode mode = Mode::Run;
        std::string image;
        std::string compose_file;
        bool find_compose = false;
        bool discover_http = false;
        // Only templates for automatically selected routes, never query values or credentials.
        std::vector<std::string> route_templates;
        bool uses_compose() const { return find_compose || !compose_file.empty(); }
        int readiness_timeout = 15;
        std::string compose_service;
        std::string report;
        std::string project;
        std::string repo = ".";
        std::string baseline;
        std::string candidate;
        Traffic traffic;
        NginxImport import_settings;

        int port = 80;
        int concurrency = 32;
        bool monitor = false;
        std::optional<double> p95_regression;
        std::optional<double> p99_regression;
        std::optional<double> throughput_regression;
        int replicas = 3;
        std::vector<unsigned> weights;
        std::vector<std::string> strategies;
        int rounds = 3;
    };

}
