import "../research/style.css";
import "../site/site.css";
export const metadata = {
  title: "Chronos · Markets & Exchange Research",
  description:
    "Explore historical ECB exchange rates, simulate paper orders and compare deterministic backtests in Chronos.",
};
export default function Layout({ children }: { children: React.ReactNode }) {
  return (
    <html lang="en">
      <body>{children}</body>
    </html>
  );
}
