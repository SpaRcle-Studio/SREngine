//
// Created by Monika on 31.12.2026.
//

class NavigationDemoDoor : ScriptBehaviour
{
    EntityRef<GameObject> panel;
    float openTime = 10.0f;
    float closedTime = 10.0f;

    private NavModifierVolume@ m_volume;
    private float m_timeLeft = 0.0f;

    void Awake()
    {
        gameObject.GetComponent(@m_volume);
    }

    void Start()
    {
        SetOpen(true);
    }

    void Update(float dt)
    {
        if (m_volume is null)
            return;

        m_timeLeft -= dt;
        if (m_timeLeft <= 0.0f)
            SetOpen(!m_volume.IsPassable());
    }

    private void SetOpen(bool isOpen)
    {
        m_timeLeft = isOpen ? openTime : closedTime;

        if (m_volume !is null)
            m_volume.SetPassable(isOpen);

        GameObject@ panelObject = panel.get();
        if (panelObject !is null)
            panelObject.SetEnabled(!isOpen);
    }
}
