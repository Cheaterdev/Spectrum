export module GUI:Tree;

import :Base;
import :ScrollContainer;
import :Image;
import :Label;
import :VectorIcon;

export namespace GUI
{

    namespace Elements
    {
        template<class TreeNode, class creator>
        class TreeElement;

        template<class TreeNode, class creator>
        class TreeView;

        template<class TreeNode, class creator>
        class Line;


        // Expand/collapse arrow: chevron_right when collapsed, chevron_down when
        // expanded, turning between the two (the chevron_0..chevron_90 icons) when
        // it changes inside a UI.
        class ToggleIcon : public VectorIcon
        {
            public:

                using ptr = s_ptr<ToggleIcon>;
                std::function<void()> on_toogle;


                ToggleIcon();
                virtual bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override;

                // Inverted, as the callers that predate set_expanded use it:
                // true = collapsed (right arrow), false = expanded (down arrow).
                void toogle(bool v);

                // Turns the arrow to the expanded (down) or collapsed (right) pose;
                // without a UI, or with animations off, it jumps there.
                void set_expanded(bool expanded);

                virtual void think(float dt) override;

                // 0 = pointing right (collapsed) ... 1 = pointing down (expanded).
                float turn_amount() const { return turn; }

            private:
                float turn = 0.0f;          // 0 = right, 1 = down
                float turn_target = 0.0f;
                int   shown_step = 0;       // icon currently set, in 10-degree steps
                void  show();
        };
    	
     

        // Draws a SlidingHighlight bar (y and h relative to content_y) over x..x+w,
        // clipped to box. Out of line: the Renderer is not visible from this file.
        void draw_selection_bar(Base::Context& c, const rect& box, float content_y, const SlidingHighlight& bar, float x, float w, float strength = 1.0f);

    	class LineBase: public Base
    	{
    	protected:
            bool dropping = false;

            // Only the drop target: the selection highlight is the tree's sliding bar.
            void draw(Context& c);
    	};
    	inline float tree_row_padding = 0;
    	template<class TreeNode, class Creator>
        class Line : public LineBase
        {
              

            public:
                GUI::Elements::TreeElement<TreeNode, Creator>* owner;

           
                void draw(Context& c)
                {
                    LineBase::draw(c);
                }
                void on_drop_leave(GUI::DragNDropPackage::ptr)
                {
                    dropping = false;
                }

                void on_drop_enter(GUI::DragNDropPackage::ptr)
                {
                    dropping = true;
                }


                bool can_accept(GUI::DragNDropPackage::ptr p)
                {
                    bool is_tree = p->name == "tree_item";

                    if (!is_tree)
                        return false;

                    auto elem = dynamic_cast<Line<TreeNode, Creator>*>(p->element.lock().get());
                    return !owner->node->is_parent(elem->owner->node);
                }

                bool on_drop(GUI::DragNDropPackage::ptr p, vec2)
                {
                    auto elem = dynamic_cast<Line<TreeNode, Creator>*>(p->element.lock().get());
              //      owner->node->add_child(elem->owner->node);
                    ASSERT(false);
                    return true;
                }

                bool need_drag_drop()
                {
                    return owner->main_tree.lock()->draggable;
                }

                bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos)
                {
                    if (button == MouseButton::Left)
                        if (action == MouseAction::Down)
                            owner->main_tree.lock()->on_select_internal(owner->template get_ptr<TreeElement<TreeNode,Creator>>());

                    return true;
                }

                Line(GUI::Elements::TreeElement<TreeNode,Creator>* owner)
                {
                    this->owner = owner;
                    owner->row = this;
                    docking = GUI::Dock::Top;
                    height_size = GUI::SizeType::MatchChildren;
                    width_size = GUI::SizeType::MatchParent;
                    x_type = GUI::PosXType::Left;
                    set_package("tree_item");
                }


        };
    	
        template<class TreeNode>
        class TreeCreator
        {
            using Creator = TreeCreator<TreeNode>;
        public:
            using ptr = s_ptr<TreeCreator<TreeNode>>;


           virtual void init_element(TreeElement<TreeNode, Creator>* tree, TreeNode* elem)
            {
                Base::ptr l(new Line<TreeNode,Creator>(tree));

                Base::ptr space(new Base);

                space->size = { elem->calculate_depth() * 10,0 };
                space->docking = Dock::Left;
                l->add_child(space);

                ToggleIcon::ptr	open_icon(new ToggleIcon());

                open_icon->on_toogle = [tree]() {tree->toogle();};
                //  open_icon->texture = HAL::Texture::null;
              //    open_icon->size = { 16, 16 }; // SizeType::MatchParent;
                open_icon->docking = Dock::Left;

                open_icon->visible = elem->get_child_count() > 0;
                l->add_child(open_icon);
                /*    image::ptr icon(new image());
                    //
                    icon->size = { 16, 16 }; // SizeType::MatchParent;
                    icon->docking = Dock::Left;
                    icon->width_size = SizeType::Fixed;
                    icon->height_size = SizeType::Fixed;
                    l->add_child(icon);*/
                Label::ptr label_text(new Label());
                label_text->docking = Dock::Left;
                label_text->text = convert(elem->get_name());
                label_text->magnet_text = FW1_TEXT_FLAG::FW1_LEFT | FW1_TEXT_FLAG::FW1_VCENTER | FW1_TEXT_FLAG::FW1_NOWORDWRAP;
                label_text->margin = { 5, tree_row_padding, 0, tree_row_padding };
                l->add_child(label_text);
                tree->add_child(l);

                // A new element starts expanded.
                open_icon->set_expanded(true);

                tree->on_toogle = [open_icon](bool expanded)
                {
                    open_icon->set_expanded(expanded);
                };
            }

        };
        class OtherAll : public GUI::Base
        {
        public:
            using ptr = s_ptr<OtherAll>;
            std::function<void()> on_empty;

            virtual void remove_child(GUI::Base::ptr obj) override
            {
                Base::remove_child(obj);

                if (childs.size() == 0)
                    on_empty();
            }


        };

    	template<class TreeNode, class Creator =   TreeCreator<TreeNode> >
        class TreeElement : public Base
        {
                friend class GUI::Elements::TreeView<TreeNode, Creator>;
                friend class ToggleIcon;
                friend class Line<TreeNode,Creator>;

                using CreatorType = typename Creator::ptr;
                //  label::ptr label_text;
                //   image::ptr icon;
           //     image::ptr open_icon;
                OtherAll::ptr other;
		        w_ptr<GUI::Elements::TreeView<TreeNode, Creator>> main_tree;
                CreatorType creator;

            public:


				events::event<bool> on_toogle;
                bool selected = false;
                // The element's own row (the line the creator built), for the tree's selection bar.
                Base* row = nullptr;

                TreeNode* node;
                using ptr = s_ptr<TreeElement>;
                using wptr = w_ptr<TreeElement>;

                void init(CreatorType creator, TreeNode* node)
                {
                    auto tree_elem = add_tree(creator, node);
                    tree_elem->node = node;
                //    node->register_listener(tree_elem.get());

                    for (int i = 0; i < node->get_child_count(); i++)
                        tree_elem->init(creator, node->get_child(i));
                }

                virtual void on_empty()
                {
                    //      open_icon->texture = HAL::Texture::null;
                    //      icon->texture = HAL::Texture::null;
                }


                GUI::Elements::TreeElement<TreeNode,Creator>::ptr add_tree(CreatorType creator, TreeNode* elem)
                {
                    TreeElement<TreeNode,Creator>::ptr res(new TreeElement<TreeNode,Creator>(creator, elem));
                    other->add_child(res);
                    res->main_tree = main_tree;
                    return res;
                }

               TreeElement(CreatorType creator, TreeNode* elem)
                {
                    this->creator = creator;
                    thinkable = true;   // drives the expand / collapse animation
                    height_size = SizeType::MatchChildren;
                    width_size = SizeType::MatchParent;
                    size = { 100, 0 };
                    x_type = PosXType::Left;
                    docking = Dock::Top;
          
                    other.reset(new OtherAll());
                    other->docking = Dock::Top;
                    other->height_size = SizeType::MatchChildren;
                    other->width_size = SizeType::MatchParent;
                    other->x_type = PosXType::Left;
                    other->padding = { 0, 2, 0, 2 };
                    other->on_empty = [this]() {on_empty();};
                  

                    creator->init_element(this, elem);  
                    add_child(other);
                    elem->event_on_add_child.register_handler(this, [this](BaseTree* child)
                    {
                            init(this->creator, static_cast<TreeNode*>(child));
                    });

                    elem->event_on_remove.register_handler(this, [this]()
                        {
//                            run_on_ui([this]() {  remove_from_parent(); });
                        });

                }


                // Expand / collapse. With animations on, the children slide open or
                // shut: their height eases between 0 and the measured height while
                // they fade as a group. A toggle mid-animation reverses it.
                void toogle()
                {
                    expanded = !expanded;
                    on_toogle(expanded);

                    if (!user_ui || !user_ui->window_animations)
                    {
                        other->visible = expanded;
                        return;
                    }

                    anim_target = expanded ? 1.0f : 0.0f;

                    if (animating)
                        return;   // think() turns around

                    if (expanded)
                    {
                        // Shut and invisible from the first frame; the children are laid
                        // out meanwhile and measured from their own bounds (see
                        // natural_height). Measuring through other's MATCH_CHILDREN
                        // height instead pushed every row below down by the full height
                        // for the frames that takes, then snapped them back.
                        other->height_size = SizeType::Fixed;
                        other->size = vec2(other->size->x, 0.0f);
                        other->visible = true;
                        other->layer_opacity = 0.0f;
                        anim_s = 0.0f;
                        measure_frames = 2;
                    }
                    else
                    {
                        const float height = other->get_render_bounds().h / std::max(other->result_scale, 0.001f);
                        if (height <= 0.5f)
                        {
                            other->visible = false;
                            return;
                        }
                        anim_height = height;
                        other->height_size = SizeType::Fixed;
                        other->size = vec2(other->size->x, height);
                        anim_s = 1.0f;
                        measure_frames = 0;
                    }

                    animating = true;
                }

                virtual void think(float dt) override
                {
                    if (!animating)
                        return;

                    if (measure_frames > 0)
                    {
                        if (--measure_frames > 0)
                            return;

                        // The children are laid out at their natural height now.
                        if (anim_target <= 0.0f)   // collapsed again while measuring
                        {
                            other->height_size = SizeType::MatchChildren;
                            other->visible = false;
                            other->layer_opacity = 1.0f;
                            animating = false;
                            return;
                        }

                        const float height = natural_height();
                        if (height <= 0.5f)
                        {
                            other->height_size = SizeType::MatchChildren;
                            other->layer_opacity = 1.0f;
                            animating = false;
                            return;
                        }
                        anim_height = height;
                    }

                    constexpr float duration = 0.18f;
                    const float step = dt / duration;
                    anim_s = anim_s < anim_target ? std::min(anim_s + step, anim_target) : std::max(anim_s - step, anim_target);

                    const float eased = anim_s * anim_s * (3.0f - 2.0f * anim_s);
                    other->size = vec2(other->size->x, anim_height * eased);
                    other->layer_opacity = eased;

                    if (anim_s == anim_target)
                    {
                        other->height_size = SizeType::MatchChildren;
                        other->layer_opacity = 1.0f;
                        other->visible = anim_target > 0.0f;
                        animating = false;
                    }
                }

            private:
                // Height of the children laid out at their natural size, UI px, read from
                // the children's own bounds (0 when none has been laid out yet).
                float natural_height()
                {
                    const rect box = other->get_render_bounds();
                    float bottom = box.y;

                    for (int i = 0; i < other->get_child_count(); i++)
                    {
                        auto* child = other->get_child(i);

                        if (!child->visible.get())
                            continue;

                        const rect cb = child->get_render_bounds();
                        bottom = std::max(bottom, cb.y + cb.h);
                    }

                    if (bottom <= box.y)
                        return 0.0f;

                    return (bottom - box.y) / std::max(other->result_scale, 0.001f) + other->padding->bottom;
                }

                bool  expanded = true;
                bool  animating = false;
                float anim_s = 1.0f;          // 0 = collapsed, 1 = expanded
                float anim_target = 1.0f;
                float anim_height = 0.0f;     // natural height of the children, UI px
                int   measure_frames = 0;
            public:

        };


        template<class TreeNode, class Creator =   TreeCreator<TreeNode>>
        class TreeView : public ScrollContainer
        {
                friend class TreeElement<TreeNode>;
                friend class ToggleIcon;
                friend class Line<TreeNode,Creator>;
                w_ptr<TreeElement<TreeNode,Creator>> selected_item ;
                using CreatorPtrType = typename Creator::ptr;

                using ElementType = typename TreeElement<TreeNode,Creator>::ptr;
                void on_select_internal(ElementType elem)
                {
                    auto prev = selected_item.lock();

                    if (prev)
                        prev->selected = false;

                    selected_item = elem;

                    if (elem)
                        elem->selected = true;

                     on_select(elem->node);
                }
                CreatorPtrType creator;



                // The selection highlight: one bar that slides to the selected row
                // (x and width follow the row; y and height are eased, relative to
                // the scrolled content).
                SlidingHighlight bar;
                float bar_x = 0.0f, bar_w = 0.0f;
                Base* bar_row = nullptr;   // the row the bar is on, to tell a move from a new selection
                // The row under the cursor: a fainter bar, same idea.
                SlidingHighlight hover_bar;
                float hover_x = 0.0f, hover_w = 0.0f;
                Base* hover_row = nullptr;

                virtual void on_pre_render(Context& c) override
                {
                    ScrollContainer::on_pre_render(c);

                    auto item = selected_item.lock();
                    Base* row = item ? item->row : nullptr;

                    float y = 0.0f, h = 0.0f;
                    if (row)
                    {
                        const rect rb = row->get_render_bounds();
                        y = rb.y - contents->get_render_bounds().y;
                        h = rb.h;
                        bar_x = rb.x;
                        bar_w = rb.w;

                        // Same row, pushed by an expanding branch: stay on it.
                        if (row == bar_row)
                            bar.follow(y, h);
                    }

                    bar_row = row;
                    const bool animate = user_ui && user_ui->window_animations;
                    bar.update(row != nullptr, y, h, c.delta_time, !animate);

                    // The row under the cursor: the hit test finds a label or an
                    // icon, so go up to the nearest row of this tree. A nested
                    // tree's row is found first, as it should be.
                    Base* hovered = nullptr;
                    if (user_ui)
                        if (auto hit = user_ui->get_hovered().lock())
                        {
                            Base* candidate = nullptr;
                            bool inside = false;
                            for (Base* p = hit.get(); p; p = p->get_raw_parent())
                            {
                                if (!candidate)
                                    if (auto* l = dynamic_cast<LineBase*>(p))
                                        candidate = l;

                                if (p == this)
                                {
                                    inside = true;
                                    break;
                                }
                            }

                            if (inside)
                                hovered = candidate;
                        }

                    float hover_y = 0.0f, hover_h = 0.0f;
                    if (hovered)
                    {
                        const rect rb = hovered->get_render_bounds();
                        hover_y = rb.y - contents->get_render_bounds().y;
                        hover_h = rb.h;
                        hover_x = rb.x;
                        hover_w = rb.w;

                        if (hovered == hover_row)
                            hover_bar.follow(hover_y, hover_h);
                    }

                    hover_row = hovered;
                    hover_bar.update(hovered != nullptr, hover_y, hover_h, c.delta_time, !animate);
                }

                void  draw(Context& c)
                {
              ///      context.renderer->draw_container(get_ptr(), c);
                    // Under the rows, inside the tree.
                    const float content_y = contents->get_render_bounds().y;
                    draw_selection_bar(c, get_render_bounds(), content_y, hover_bar, hover_x, hover_w, 0.22f);
                    draw_selection_bar(c, get_render_bounds(), content_y, bar, bar_x, bar_w);
                }


            public:

                events::event<TreeNode*> on_select;
                bool draggable = false;
                //tree_contoller_base* controller;
                using ptr = s_ptr<TreeView>;
                using wptr = w_ptr<TreeView>;

         
                void init(TreeNode* root)
                {
                    //this->controller = controller;
                    //  BaseTree* root = controller->get_root();
                    auto root_elem = add_tree(root);
             //       root->register_listener(root_elem.get());
                    root_elem->node = root;

                    for (int i = 0; i < root->get_child_count(); i++)
                        root_elem->init(creator, root->get_child(i));
                }





                ElementType add_tree(TreeNode* elem)
                {
                    ElementType res(new TreeElement<TreeNode,Creator>(creator, elem));
                    contents->add_child(res);
                    res->main_tree = get_ptr<GUI::Elements::TreeView<TreeNode, Creator>>();
                    return res;
                }

               TreeView(CreatorPtrType creator = std::make_shared<Creator>())
        		{
                    contents->size = { 20, 00 };
                    contents->width_size = SizeType::MatchParent;
                    contents->height_size = SizeType::MatchChildren;
                    x_type = PosXType::Left;
                    this->creator = creator;
                }

        };
    }
}