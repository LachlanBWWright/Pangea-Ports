(() => {
    const stats = {
        frames: 0, draws: 0, indexedLines: 0, filled: 0, readbacks: 0, texturesCreated: 0, contextLosses: 0,
        vertexBytes: 0, indexBytes: 0, packedTerrainUpdates: 0, reflections: 0, indexedVAODraws: 0,
        indexBindingQueries: 0,
        lightingUniformWrites: 0, duplicateLightingUniformWrites: 0,
    };
    window.renderProbe = stats;
    document.addEventListener("webglcontextlost", () => stats.contextLosses++, true);
    stats.levelFiles = [];
    const reflectionLocations = new WeakSet();
    const lightingLocations = new WeakMap();
    const boundVAOs = new WeakMap();
    const observedVAOExtensions = new WeakSet();
    const instrumentedModules = new WeakSet();
    const instrumentedFS = new WeakSet();
    let gameModule;

    function observeFiles() {
        const fs = gameModule?.FS;
        if (!fs || instrumentedFS.has(fs)) return;
        instrumentedFS.add(fs);
        const open = fs.open;
        fs.open = function (...args) {
            const stream = open.apply(this, args);
            if (/\.(ter(?:\.rsrc)?|tun|map-[1-3])$/i.test(stream.path)
                && !stats.levelFiles.includes(stream.path)) {
                stats.levelFiles.push(stream.path);
            }
            return stream;
        };
    }

    Object.defineProperty(window, "Module", {
        configurable: true,
        get: () => gameModule,
        set(module) {
            gameModule = module;
            if (!module || instrumentedModules.has(module)) return;
            instrumentedModules.add(module);
            const original = module.onRuntimeInitialized;
            module.onRuntimeInitialized = function (...args) {
                observeFiles();
                return original?.apply(this, args);
            };
        },
    });

    function draw(mode) {
        stats.draws++;
        if (mode >= 4 && mode <= 6) stats.filled++;
    }

    function upload(target, source, offset = 0, length = 0) {
        if (!ArrayBuffer.isView(source)) return;
        const bytes = (length || (source.length - offset)) * source.BYTES_PER_ELEMENT;
        if (target === 0x8892) stats.vertexBytes += bytes;
        if (target === 0x8893) stats.indexBytes += bytes;
    }

    const observe = {
        getExtension(extension, name) {
            if (!extension || name !== "OES_vertex_array_object" || observedVAOExtensions.has(extension)) return;
            observedVAOExtensions.add(extension);
            const context = this;
            const bind = extension.bindVertexArrayOES;
            extension.bindVertexArrayOES = function (vao) {
                bind.call(this, vao);
                boundVAOs.set(context, vao);
            };
        },
        bindVertexArray(result, vao) {
            boundVAOs.set(this, vao);
        },
        drawElements(result, mode) {
            draw(mode);
            if (mode === 1) stats.indexedLines++;
            if (boundVAOs.get(this)) stats.indexedVAODraws++;
        },
        drawArrays: (result, mode) => draw(mode),
        readPixels: () => stats.readbacks++,
        getParameter: (result, parameter) => {
            if (parameter === 0x8895) stats.indexBindingQueries++;
        },
        createTexture: () => stats.texturesCreated++,
        bufferData: (result, target, source, usage, offset, length) => upload(target, source, offset, length),
        bufferSubData: (result, target, offset, source, first, length) => upload(target, source, first, length),
        texSubImage2D: (result, target, level, x, y, width, height, format, type) => {
            if (type === 0x8034) stats.packedTerrainUpdates++;
        },
        getUniformLocation: (result, program, name) => {
            if (result && name === "u_ReflectionEnabled") reflectionLocations.add(result);
            if (result && name === "u_lighting") lightingLocations.set(result, undefined);
        },
        uniform1i: (result, location, value) => {
            if (value && reflectionLocations.has(location)) stats.reflections++;
            if (lightingLocations.has(location)) {
                stats.lightingUniformWrites++;
                if (lightingLocations.get(location) === value) stats.duplicateLightingUniformWrites++;
                lightingLocations.set(location, value);
            }
        },
    };

    for (const context of [WebGLRenderingContext, WebGL2RenderingContext]) {
        for (const [name, callback] of Object.entries(observe)) {
            const prototype = context.prototype;
            if (!Object.hasOwn(prototype, name)) continue;
            const original = prototype[name];
            prototype[name] = function (...args) {
                const result = original.apply(this, args);
                callback.call(this, result, ...args);
                return result;
            };
        }
    }

    let previous = 0;
    function frame() {
        if (stats.draws !== previous) stats.frames++;
        previous = stats.draws;
        requestAnimationFrame(frame);
    }
    requestAnimationFrame(frame);
})();
