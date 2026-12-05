const path = require("node:path");
const fs = require("node:fs");

const executable = path.resolve(process.argv[2]);
const rHome = path.resolve(process.argv[3]);

const createModule = require(executable);

createModule({
    locateFile(filename, prefix) {
        const library = path.join(rHome, "lib", filename);

        if (fs.existsSync(library)) {
            return library;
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
        }
    ]
}).catch((error) => {
    console.error(error);
    process.exitCode = 1;
});
