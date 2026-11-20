local engine = require("engine")
local p = require("pangea")
local spec = {
    vertices = {
        {x=0,y=0,z=0,u=0,v=0},
        {x=1,y=0,z=0,u=1,v=0,uv2={x=.5,y=.25}},
        {x=0,y=0,z=1,u=0,v=1},
    },
    indices = {1,2,3},
    materials = {{r=.5,g=.75,b=1,a=1}, {blend="add",unlit=true}},
}
assert(not engine.mesh(spec).ok, "staging mutated live model state")
return {onLevelStart=function()
    local created=engine.mesh(spec)
    assert(created.ok, created.message)
    local info=engine.meshInfo(created.id)
    assert(info.ok and info.materials==2 and #info.meshes==1)
    assert(info.meshes[1].layers==2 and info.meshes[1].vertices==3)
    local vertices=engine.meshVertices(created.id,1)
    assert(vertices.ok and #vertices.vertices==3 and vertices.vertices[2].uv2.x==.5)
    assert(engine.meshIndices(created.id,1).indices[3]==3)
    assert(not engine.meshVertices(created.id,1,1,4097).ok)
    assert(not engine.meshVertices(created.id,1,math.mininteger,1).ok)
    assert(not engine.meshMaterial(created.id,math.mininteger,{}).ok)
    assert(not engine.meshIndices(created.id,1,"bad",1).ok)
    local initialBytes=info.bytes
    assert(engine.texturePixels(created.id,1,{width=1,height=1,bytes=string.char(255,0,0,255)}).ok)
    assert(engine.meshInfo(created.id).bytes==initialBytes+4)
    local textureInfo=engine.meshMaterialInfo(created.id,1)
    assert(textureInfo.textured and textureInfo.width==1 and textureInfo.height==1)
    assert(not engine.texturePixels(created.id,1,{width=4097,height=1,bytes=""}).ok)
    assert(not engine.texturePixels(created.id,1,{width=2,height=2,bytes="short"}).ok)
    assert(not engine.textureBytes(created.id,1,"bad texture").ok)
    local tga=string.pack("<BBBHHBHHHHBB",0,0,2,0,0,0,0,0,1,1,24,32)..string.char(0,255,0)
    assert(engine.textureBytes(created.id,1,tga).ok)
    assert(not engine.textureBytes(created.id,1,tga:sub(1,18)).ok)
    assert(engine.meshInfo(created.id).bytes==initialBytes+4)
    assert(engine.updateMesh(created.id,spec).ok)
    local actor=p.spawn.scriptedResult(created.id,{x=0,y=0,z=0},{placement="world"})
    assert(actor.ok,actor.message)
    assert(engine.meshMaterial(created.id,2,{offsetU=.5,offsetV=-.5,scaleU=2,scaleV=3,blend="multiply",depthWrite=false,cullBack=true}).ok)
    assert(engine.meshMaterial(created.id,2,{uvMode="sphere",rotationUV=.25,alphaCutoff=.5}).ok)
    assert(engine.meshMaterialInfo(created.id,2).uvMode=="sphere")
    assert(not engine.meshMaterial(created.id,2,{alphaCutoff=1.1}).ok)
    assert(not engine.meshMaterial(created.id,2,{uvMode="bad"}).ok)
    assert(not engine.meshMaterial(created.id,2,{blend="garbage"}).ok)
    assert(not engine.meshMaterial(created.id,3,{}).ok)
    assert(not engine.meshMaterial(created.id,1,{depthTest="no"}).ok)
    spec.indices={1,2,4}
    assert(not engine.updateMesh(created.id,spec).ok)
    assert(engine.meshInfo(created.id).bytes==initialBytes,"failed mutation changed model")
    spec.indices={1,2,3}
    spec.vertices[2].x=4
    assert(engine.updateMesh(created.id,spec).ok)
    assert(p.object.bounds(actor.primary).max.x==4,"live instance did not observe updated bounds")
    assert(not engine.texture(created.id,1,"../escape.png").ok)
    assert(not engine.texture(created.id,1,"missing.png").ok)
    assert(engine.meshInfo(created.id).bytes==initialBytes)
    assert(not engine.releaseModel(created.id).ok)
    assert(p.object.deleteResult(actor.primary).ok)
    assert(engine.releaseModel(created.id).ok)
    assert(not engine.meshInfo(created.id).ok)
    local replaced=engine.mesh(spec)
    assert(replaced.ok and replaced.id~=created.id)
    assert(not engine.updateMesh(created.id,spec).ok)
    assert(engine.releaseModel(replaced.id).ok)
end}
