export function LogoMark({ size = 32 }: { size?: number }) {
  return (
    <div className="brand-mark" style={{ width: size, height: size }}>
      <svg width={size * 0.62} height={size * 0.62} viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth={2} strokeLinejoin="round" aria-hidden="true">
        <path d="M7 17.5a4.5 4.5 0 0 1 .4-9A6 6 0 0 1 18.8 10 4 4 0 0 1 18 17.5z" />
        <circle cx="10" cy="13.5" r="1.1" fill="currentColor" stroke="none" />
        <circle cx="15" cy="13.5" r="1.1" fill="currentColor" stroke="none" />
      </svg>
    </div>
  );
}
