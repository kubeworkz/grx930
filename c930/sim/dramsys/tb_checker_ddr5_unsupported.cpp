// Checks that CheckerDDR5 stops the run when it receives an unsupported command.

#include "DRAMSys/configuration/json/DRAMSysConfiguration.h"
#include "DRAMSys/configuration/memspec/MemSpecDDR5.h"
#include "DRAMSys/controller/McConfig.h"
#include "DRAMSys/controller/checker/CheckerDDR5.h"

#include <systemc>
#include <tlm>

#include <iostream>
#include <variant>

int sc_main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: tb_checker_ddr5_unsupported <config>\n";
        return 2;
    }

    auto config = DRAMSys::Config::from_path(argv[1]);
    const auto& ddr5Spec =
        std::get<DRAMUtils::MemSpec::MemSpecDDR5>(config.memspec.getVariant());
    DRAMSys::MemSpecDDR5 memSpec(ddr5Spec);
    const DRAMSys::McConfig mcConfig(config.mcconfig, memSpec.tCK);
    DRAMSys::CheckerDDR5 checker(memSpec, mcConfig);

    tlm::tlm_generic_payload payload;

    std::cout << "[checker-test] sending REFPB to CheckerDDR5\n";
    checker.insert(DRAMSys::Command::REFPB, payload, 0);

    std::cerr << "[checker-test] FAIL: unsupported command was accepted\n";
    return 1;
}
