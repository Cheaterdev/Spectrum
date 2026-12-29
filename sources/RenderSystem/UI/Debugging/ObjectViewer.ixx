export module GUI:Debug.ObjectViewer;
import Core;
import :Tree;

using namespace GUI;

using namespace GUI::Elements;

export  class ObjectTreeCreator
{
public:
	using ptr = s_ptr<ObjectTreeCreator>;
	virtual void init_element(TreeElement<member_item, ObjectTreeCreator>* tree, member_item* elem);
};
