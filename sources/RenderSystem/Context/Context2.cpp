module Graphics:Context;

import Core;
import HAL;
import Generated.Meshes.Common;

MeshRenderContext::MeshRenderContext()
{
}

void MeshRenderContext::begin()
{
	draw_count = 0;
}

void GBuffer::set_table(Table::Meshes::GBuffer& table)
{
	table.GetAlbedo() = albedo.texture_2d;
	table.GetNormals() = normals.texture_2d;
	table.GetSpecular() = specular.texture_2d;
	table.GetDepth() = depth_mips.texture_2d;
	table.GetMotion() = speed.texture_2d;
	// Null in passes that don't declare GBuffer_Material; only the lighting
	// passes that sample it (VSM, PSSM) do.
	table.GetMaterial() = material.texture_2d;
}
