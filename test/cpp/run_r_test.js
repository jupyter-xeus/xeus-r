const path = require("node:path");
const fs = require("node:fs");

const executable = path.resolve(process.argv[2]);
const rHome = path.resolve(process.argv[3]);

const createModule = require(executable);

createModule({
    locateFile(filename, prefix) {
        // Side modules: R's own libraries, then those of the environment
        // R is installed in (R_HOME is <prefix>/lib/R), such as xeus.
        for (const dir of [path.join(rHome, "lib"), path.dirname(rHome)]) {
            const library = path.join(dir, filename);

            if (fs.existsSync(library)) {
                return library;
            }
        }

        return path.join(prefix, filename);
    },

    preRun: [
        (module) => {
            const { FS, ENV } = module;

            FS.mkdirTree("/lib/R");

            FS.mount(
                FS.filesystems.NODEFS,
                { root: rHome },
                "/lib/R"
            );

            ENV.R_HOME = "/lib/R";
            ENV.R_INSTALL_LIBRARY = "/lib/R/library";
            ENV.R_ENVIRON = "/lib/R/etc/Renviron";
            ENV.R_ENABLE_JIT = "0";
            // English messages, which the tests compare with English
            // text, as for the native tests.
            ENV.LANGUAGE = "en";
        }
    ]
}).catch((error) => {
    console.error(error);
    process.exitCode = 1;
});
