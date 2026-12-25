module GUI:Resizable;
import :Renderer;


void GUI::Elements::Resizable::allow_resize(bool value)
{
	for (auto r : resizers)
	{
		if (!r) continue;

		r->visible = value;
	}
}

GUI::Elements::Resizable::Resizable()
{
	resizers[2].reset(new Resizer());
	resizers[2]->docking = Dock::Bottom;
	resizers[2]->dir = Direction::Bottom;
	resizers[2]->target = this;
	add_child(resizers[2]);

	resizers[1].reset(new Resizer());
	resizers[1]->docking = Dock::Left;
	resizers[1]->dir = Direction::LeftBottom;
	resizers[1]->target = this;
	resizers[2]->add_child(resizers[1]);


	resizers[3].reset(new Resizer());
	resizers[3]->docking = Dock::Right;
	resizers[3]->dir = Direction::RightBottom;
	resizers[3]->target = this;
	resizers[2]->add_child(resizers[3]);


	resizers[8].reset(new Resizer());
	resizers[8]->docking = Dock::Top;
	resizers[8]->dir = Direction::Top;
	resizers[8]->target = this;
	add_child(resizers[8]);



	resizers[7].reset(new Resizer());
	resizers[7]->docking = Dock::Left;
	resizers[7]->dir = Direction::LeftTop;
	resizers[7]->target = this;
	resizers[8]->add_child(resizers[7]);



	resizers[9].reset(new Resizer());
	resizers[9]->docking = Dock::Right;
	resizers[9]->dir = Direction::RightTop;
	resizers[9]->target = this;
	resizers[8]->add_child(resizers[9]);


	resizers[4].reset(new Resizer());
	resizers[4]->docking = Dock::Left;
	resizers[4]->dir = Direction::Left;
	resizers[4]->target = this;
	add_child(resizers[4]);

	resizers[6].reset(new Resizer());
	resizers[6]->docking = Dock::Right;
	resizers[6]->dir = Direction::Right;
	resizers[6]->target = this;
	add_child(resizers[6]);

	// Window edges stay invisible; only their cursor shows they can be grabbed.
	for (auto& r : resizers)
		if (r) r->draw_color = false;
}
